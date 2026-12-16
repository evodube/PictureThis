#pragma once

#include "Bake.h"
#include "Canvas.h"
#include "Files.h"

// Which painting has which picture: kept with the save, and put back on each painting whenever it's loaded.
//
// Threads: the game's (Update and everything that touches a painting), the render thread (OnPresent: textures), and two
// of our own (one makes the canvases' textures, one the window's thumbnails). _lock guards what they share, and is never
// held while calling into the game.
namespace pt
{
	enum class Cloth : std::uint8_t
	{
		kBuilt,  // as it was built: the clean frames' is white
		kWhite,
		kOld  // the game's old canvas, on one that's white
	};

	struct Hung
	{
		std::wstring picture;    // empty: only its frame, canvas or name's been changed
		bake::Fit    fit{ bake::Fit::kFill };
		std::uint8_t turn{ 0 };   // quarter turns clockwise
		std::uint8_t frame{ 0 };  // its finish: a place in frames::kFinishes
		std::uint32_t base{ 0 };  // the painting's base form: another object that later gets its ID isn't given its picture
		std::string   name{};     // what the player calls it. Empty: what it's called in the build menu
		bake::Nudge   nudge{};    // where on the canvas the picture is

		Cloth         cloth{ Cloth::kBuilt };  // the canvas itself: bare, or wherever it shows round the picture or through it

		[[nodiscard]] bool Nothing() const { return picture.empty() && !frame && name.empty() && cloth == Cloth::kBuilt; }
	};

	class Gallery
	{
	public:
		static Gallery& Get();

		// ---- the game's thread
		void Update();    // a few times a second
		void Hang(std::uint32_t a_ref, const std::wstring& a_picture);
		void Change(std::uint32_t a_ref, std::optional<bake::Fit> a_fit, int a_turnBy);
		void Push(std::uint32_t a_ref, int a_right, int a_down);  // the picture on its canvas, in hundredths of as far as it goes
		void Zoom(std::uint32_t a_ref, int a_percent);
		void Centre(std::uint32_t a_ref);                         // ...and not zoomed
		void TakeDown(std::uint32_t a_ref);
		void SetFrame(std::uint32_t a_ref, int a_finish);
		void SetCanvas(std::uint32_t a_ref, bool a_white);
		void SetName(std::uint32_t a_ref, std::string a_name);
		[[nodiscard]] float Aspect(std::uint32_t a_ref);   // its canvas, width / height (0: can't tell)
		[[nodiscard]] bool HasFrame(std::uint32_t a_ref);  // one that can have another finish
		void Remake();    // the size setting changed
		void Resized(std::uint32_t a_ref, float a_by);  // made so many times bigger: its picture may need more pixels, or fewer
		void Retry();     // the ones that couldn't be shown: maybe they can now
		void Forget();    // a load's coming: every painting back as it was

		// ---- the save
		void Save(const F4SE::SerializationInterface* a_intfc);
		void Load(const F4SE::SerializationInterface* a_intfc);
		void Revert();

		// ---- the window (render thread)
		[[nodiscard]] std::optional<Hung>                                On(std::uint32_t a_ref);
		[[nodiscard]] std::shared_ptr<const std::vector<files::Picture>> Pictures();  // null while they're being looked for
		void                                                             Refresh();
		struct Thumb
		{
			void* view{ nullptr };  // null: not there yet
			int   w{ 0 }, h{ 0 };
			bool  failed{ false };
		};
		// a_most: the pixels along its long side on screen. Made at just that, and made again if it's shown at another size
		[[nodiscard]] Thumb Thumbnail(const std::wstring& a_picture, int a_most);

		// ---- the render thread, each frame
		void OnPresent(ID3D11Device* a_device);

	private:
		enum class State
		{
			kFree,
			kMaking,  // our thread's on it
			kMade,    // pixels ready: the render thread makes the texture
			kShown,   // in the placeholder: a painting can have it
			kFailed,
			kLeaving  // nobody's: the render thread takes it out
		};

		struct Slot
		{
			State                            state{ State::kFree };
			std::string                      key;
			bool                             srgb{ false };
			int                              users{ 0 };
			std::uint32_t                    made{ 0 };   // which use of the slot this is (a late result for an old one is dropped)
			std::uint64_t                    since{ 0 };  // the frame it began leaving
			bake::Texture                    pixels;
			ComPtr<ID3D11ShaderResourceView> view;
			RE::BSGraphics::Texture*         patched{ nullptr };
			ID3D11ShaderResourceView*        before{ nullptr };
		};

		struct Part
		{
			canvas::Binding binding;
			int             slot{ -1 };
			int             next{ -1 };  // what it's to show instead, once that's made
			canvas::Found   found;       // measured, waiting for its texture
		};

		// the rest of what's canvas, in another colour than it was built in
		struct Cover
		{
			int                          want{ 0 };  // which cloth, and whether the front's bare; 0: as built
			int                          slot{ -1 };
			std::vector<canvas::Found>   found;  // waiting for their colour
			std::vector<canvas::Binding> bindings;
		};

		struct Live
		{
			RE::NiPointer<RE::NiAVObject> root;
			Part                          canvas, frame;
			Cover                         cover;
		};

		struct Mini
		{
			ComPtr<ID3D11ShaderResourceView> view;
			bake::Image                      pixels;
			int                              w{ 0 }, h{ 0 };
			int                              most{ 0 };  // the size it was last asked for at
			bool                             asked{ false }, failed{ false };
			std::uint64_t                    used{ 0 };
		};

		void Step(Part& a_part, RE::TESObjectREFR* a_ref, const Hung& a_hung, const Live& a_live);
		int  Claim(const std::string& a_key, bool a_srgb, const std::wstring& a_picture, std::uint32_t& a_made);  // (_lock held) a slot, or -1
		int  Take(const Hung& a_hung, const canvas::Found& a_found);          // the picture's
		int  TakeFrame(const std::string& a_file, const canvas::Found& a_found);
		int  TakePlain(bool a_white, bool a_srgb);  // a canvas with nothing on it
		void StepCover(Live& a_live, RE::TESObjectREFR* a_ref, const Hung& a_hung);
		void Clear(Part& a_part);
		void Clear(Cover& a_cover);
		void Release(int& a_slot);
		void Renew(std::uint32_t a_ref, const std::function<void(Hung&)>& a_change);  // the same picture, shown another way
		void Drop(std::map<std::uint32_t, Live>::iterator a_it);
		void Work();
		void WorkThumbs();
		void Start();

		std::mutex                                         _lock;
		std::map<std::uint32_t, Hung>                      _hung;
		std::map<std::uint32_t, Live>                      _live;  // the game's thread only
		std::array<Slot, canvas::kSlots>                   _slots;
		std::uint32_t                                      _made{ 0 };
		std::uint64_t                                      _frame{ 0 };
		bool                                               _busy{ false };     // a slot is being made or let go of: the render thread looks them over
		std::uint32_t                                      _edits{ 1 };        // counts every change to _hung
		std::uint32_t                                      _seen{ 0 };         // the game's thread only: the _edits that _now is from
		std::map<std::uint32_t, Hung>                      _now;               // the game's thread only: _hung, as it goes through it
		std::uint64_t                                      _fullUntil{ 0 };    // the game's thread only: no slot free, not asked again before this
		std::condition_variable                            _wake, _wakeThumbs;
		std::deque<std::function<void()>>                  _jobs;
		std::shared_ptr<const std::vector<files::Picture>> _pictures;
		std::map<std::wstring, Mini>                       _thumbs;
		std::deque<std::wstring>                           _wanted;  // thumbnails, the newest asked for first
		std::vector<std::pair<std::uint64_t, ComPtr<ID3D11ShaderResourceView>>> _old;  // let go of a few frames later
		std::set<std::wstring>                             _told;  // pictures already reported as unreadable
		std::map<std::uint32_t, RE::NiPoint3>              _where;  // the game's thread only: paintings loaded this session
	};
}
