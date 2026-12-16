#include "Files.h"

#include "Settings.h"
#include "Text.h"
#include "Walk.h"

#include <Psapi.h>
#include <ShlObj.h>
#include <shlwapi.h>

namespace fs = std::filesystem;

namespace pt::files
{
	namespace
	{
		constexpr std::array<std::wstring_view, 4> kTypes{ L".png", L".jpg", L".jpeg", L".webp" };

		// My Games\Fallout4\PictureThis\Cache (not in Data: Mod Organizer would collect it in Overwrite)
		const fs::path& CacheFolder()
		{
			static const fs::path folder = [] {
				wchar_t* documents = nullptr;
				fs::path out;
				if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &documents)) && documents) {
					out = fs::path(documents) / L"My Games" / L"Fallout4" / L"PictureThis" / L"Cache";
					std::error_code ec;
					fs::create_directories(out, ec);
					if (ec) {
						log::warn("no cache folder ({}): pictures are made again each time", ec.message());
						out.clear();
					}
				}
				::CoTaskMemFree(documents);
				return out;
			}();
			return folder;
		}

		std::string Why(HRESULT a_hr)
		{
			return a_hr == WINCODEC_ERR_COMPONENTNOTFOUND     ? "Windows can't read it: damaged, or (WEBP) the Microsoft Store's WebP Image Extensions aren't installed" :
			       a_hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || a_hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) ?
			                                                    "the file isn't there" :
			                                                    std::format("error {:#x}", static_cast<std::uint32_t>(a_hr));
		}

		// how a photo's camera was held (EXIF), as a WIC turn
		WICBitmapTransformOptions PhotoTurn(IWICBitmapFrameDecode* a_frame)
		{
			ComPtr<IWICMetadataQueryReader> meta;
			PROPVARIANT                     v;
			::PropVariantInit(&v);
			auto out = WICBitmapTransformRotate0;
			if (SUCCEEDED(a_frame->GetMetadataQueryReader(&meta)) &&
				(SUCCEEDED(meta->GetMetadataByName(L"/app1/ifd/{ushort=274}", &v)) || SUCCEEDED(meta->GetMetadataByName(L"/ifd/{ushort=274}", &v))) &&
				v.vt == VT_UI2) {
				switch (v.uiVal) {
				case 2: out = WICBitmapTransformFlipHorizontal; break;
				case 3: out = WICBitmapTransformRotate180; break;
				case 4: out = WICBitmapTransformFlipVertical; break;
				case 6: out = WICBitmapTransformRotate90; break;
				case 8: out = WICBitmapTransformRotate270; break;
				default: break;
				}
			}
			::PropVariantClear(&v);
			return out;
		}

		// The pictures' folder where it really is. Mod Organizer shows the game a Data folder put together when the game
		// starts: files added to the mod after that can be seen in it but not opened, and new folders not entered. Windows
		// knows which file our DLL was really loaded from, and the pictures' folder is in the same mod.
		const fs::path& ModFolder()
		{
			static const fs::path found = []() -> fs::path {
				wchar_t device[2048]{};
				if (::GetMappedFileNameW(::GetCurrentProcess(), reinterpret_cast<void*>(&ModFolder), device, static_cast<DWORD>(std::size(device))) == 0) {
					log::warn("where the plugin is on disk: error {}", ::GetLastError());
					return {};
				}
				// "\Device\HarddiskVolume3\..." to "G:\..."
				const std::wstring_view name(device);
				fs::path                dll;
				for (wchar_t letter = L'A'; letter <= L'Z' && dll.empty(); ++letter) {
					const wchar_t drive[3]{ letter, L':', L'\0' };
					wchar_t       target[512]{};
					if (::QueryDosDeviceW(drive, target, static_cast<DWORD>(std::size(target))) == 0) {
						continue;
					}
					const std::wstring_view t(target);
					if (!t.empty() && name.size() > t.size() && name.starts_with(t) && name[t.size()] == L'\\') {
						dll = std::wstring(drive) + std::wstring(name.substr(t.size()));
					}
				}
				const auto plugins = dll.parent_path();  // <mod>\F4SE\Plugins
				if (dll.empty() || LowerW(plugins.filename().wstring()) != L"plugins" || LowerW(plugins.parent_path().filename().wstring()) != L"f4se") {
					log::warn("where the plugin is on disk: '{}' isn't in F4SE\\Plugins", Narrow(device));
					return {};
				}
				auto            folder = plugins.parent_path().parent_path() / L"PictureThis";
				std::error_code ec;
				fs::create_directories(folder, ec);
				log::info("the pictures' folder on disk: '{}'", Narrow(folder.wstring()));
				return folder;
			}();
			return found;
		}

		// Where pictures are looked for. The game's Data first: another mod can bring pictures too.
		std::vector<fs::path> Roots()
		{
			std::vector<fs::path> out{ Settings::Get().PicturesFolder() };
			if (Settings::Get().folder.empty() && !ModFolder().empty()) {
				out.push_back(ModFolder());
			}
			return out;
		}

		// (Windows' own messages come in its language and code page, the log is UTF-8)
		std::string Printable(std::string a_text)
		{
			std::ranges::replace_if(a_text, [](unsigned char c) { return c < 0x20 || c > 0x7E; }, '?');
			return a_text;
		}

		// (opened, not just asked after: Mod Organizer can name a file it won't open)
		bool Opens(const fs::path& a_path)
		{
			const auto file = ::CreateFileW(a_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
				FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE) {
				return false;
			}
			::CloseHandle(file);
			return true;
		}

		bool ReadAll(const fs::path& a_path, std::vector<std::uint8_t>& a_out)
		{
			std::ifstream file(a_path, std::ios::binary);
			if (!file) {
				return false;
			}
			a_out.assign((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
			return true;
		}
	}

	namespace
	{
		// a_file: where it was listed, a_picture: its path in the pictures' folder. Each file's only looked into once, unless
		// it's changed.
		float AspectOf(const fs::path& a_file, const std::wstring& a_picture)
		{
			struct Known
			{
				fs::file_time_type when;
				float              aspect;
			};
			static std::map<std::wstring, Known> known;
			std::error_code                      ec;
			const auto                           when = fs::last_write_time(a_file, ec);
			if (const auto it = known.find(a_picture); !ec && it != known.end() && it->second.when == when) {
				return it->second.aspect;
			}
			std::ifstream in(a_file, std::ios::binary);
			if (!in) {
				in.clear();
				in.open(Locate(a_picture), std::ios::binary);
			}
			int   w = 0, h = 0;
			float aspect = 0.0f;
			if (in && look::SizeOf(in, w, h)) {
				aspect = static_cast<float>(w) / static_cast<float>(h);
				if (!ec) {
					known[a_picture] = { when, aspect };
				}
			}
			return aspect;
		}
	}

	std::vector<Picture> List()
	{
		std::vector<Picture>   out;
		std::set<std::wstring> seen;
		for (const auto& root : Roots()) {
			std::vector<std::pair<fs::path, std::string>> problems;
			const auto                                    before = out.size();
			for (const auto& file : Walk(root, problems)) {
				if (std::ranges::find(kTypes, LowerW(file.extension().wstring())) == kTypes.end()) {
					continue;
				}
				const auto path = file.lexically_relative(root);
				if (seen.insert(LowerW(path.wstring())).second) {
					const float aspect = AspectOf(file, path.wstring());
					out.push_back({ path.wstring(), Narrow(path.stem().wstring()), Narrow(path.parent_path().wstring()), look::ShapeOf(aspect), aspect });
				}
			}
			log::info("'{}': {} pictures{}", Narrow(root.wstring()), out.size() - before, before ? " more" : "");
			for (const auto& [folder, why] : problems) {
				log::info("  '{}' skipped here: {}", Narrow(folder.wstring()), Printable(why));
			}
		}
		// as Explorer sorts them: picture2 before picture10
		std::ranges::sort(out, [](const Picture& a, const Picture& b) { return ::StrCmpLogicalW(a.path.c_str(), b.path.c_str()) < 0; });
		return out;
	}

	fs::path Locate(const std::wstring& a_picture)
	{
		const auto roots = Roots();
		for (const auto& root : roots) {
			if (auto path = root / a_picture; Opens(path)) {
				return path;
			}
		}
		return roots.front() / a_picture;
	}

	std::wstring Follow(const std::wstring& a_picture)
	{
		if (Opens(Locate(a_picture))) {
			return a_picture;
		}
		// (a whole folder moved: looked through once for all of its pictures, not once for each)
		static std::vector<Picture> all;
		static std::uint64_t        looked = 0;
		if (const auto now = ::GetTickCount64(); looked == 0 || now - looked > 5000) {
			all = List();
			looked = ::GetTickCount64();
		}
		const auto     name = LowerW(fs::path(a_picture).filename().wstring());
		std::wstring   found;
		std::uintmax_t size = 0;
		for (const auto& p : all) {
			if (LowerW(fs::path(p.path).filename().wstring()) != name) {
				continue;
			}
			const auto path = Locate(p.path);
			if (!Opens(path)) {
				continue;
			}
			std::error_code ec;
			const auto      bytes = fs::file_size(path, ec);
			if (found.empty()) {
				found = p.path;
				size = bytes;
			} else if (bytes != size) {
				return {};  // two different pictures of that name: not for us to guess
			}
		}
		return found;
	}

	const fs::path& ShownFolder()
	{
		static const fs::path folder = [] {
			std::error_code ec;
			return Settings::Get().folder.empty() && !ModFolder().empty() ? ModFolder() : fs::absolute(Settings::Get().PicturesFolder(), ec);
		}();
		return folder;
	}

	bool Decode(const fs::path& a_path, int a_most, bake::Image& a_out, std::string& a_error)
	{
		// (each worker thread starts COM for itself, see Gallery)
		ComPtr<IWICImagingFactory>    factory;
		ComPtr<IWICBitmapDecoder>     decoder;
		ComPtr<IWICBitmapFrameDecode> frame;
		HRESULT                       hr = ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
		if (SUCCEEDED(hr)) {
			hr = factory->CreateDecoderFromFilename(fs::absolute(a_path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
		}
		if (SUCCEEDED(hr)) {
			hr = decoder->GetFrame(0, &frame);
		}
		UINT w = 0, h = 0;
		if (SUCCEEDED(hr)) {
			hr = frame->GetSize(&w, &h);
		}
		if (FAILED(hr) || w == 0 || h == 0) {
			a_error = Why(hr);
			return false;
		}

		ComPtr<IWICBitmapSource> source = frame;
		if (const auto most = static_cast<UINT>(std::max(16, a_most)); std::max(w, h) > most) {
			const double                scale = static_cast<double>(most) / std::max(w, h);
			ComPtr<IWICBitmapScaler> scaler;
			const UINT                  sw = std::max(1u, static_cast<UINT>(w * scale)), sh = std::max(1u, static_cast<UINT>(h * scale));
			hr = factory->CreateBitmapScaler(&scaler);
			if (SUCCEEDED(hr)) {
				hr = scaler->Initialize(source.Get(), sw, sh, WICBitmapInterpolationModeFant);
			}
			if (SUCCEEDED(hr)) {
				source = scaler;
			}
		}
		ComPtr<IWICFormatConverter> rgba;
		if (SUCCEEDED(hr)) {
			hr = factory->CreateFormatConverter(&rgba);
		}
		if (SUCCEEDED(hr)) {
			hr = rgba->Initialize(source.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
		}
		if (SUCCEEDED(hr)) {
			source = rgba;
			if (const auto turn = PhotoTurn(frame.Get()); turn != WICBitmapTransformRotate0) {
				// (the turner reads its source out of order: from a bitmap in memory, not straight from the file)
				ComPtr<IWICBitmap>            held;
				ComPtr<IWICBitmapFlipRotator> turner;
				hr = factory->CreateBitmapFromSource(rgba.Get(), WICBitmapCacheOnLoad, &held);
				if (SUCCEEDED(hr)) {
					hr = factory->CreateBitmapFlipRotator(&turner);
				}
				if (SUCCEEDED(hr)) {
					hr = turner->Initialize(held.Get(), turn);
				}
				if (SUCCEEDED(hr)) {
					source = turner;
				}
			}
		}
		if (SUCCEEDED(hr)) {
			hr = source->GetSize(&w, &h);
		}
		if (SUCCEEDED(hr)) {
			a_out.w = static_cast<int>(w);
			a_out.h = static_cast<int>(h);
			a_out.px.resize(static_cast<std::size_t>(w) * h * 4);
			hr = source->CopyPixels(nullptr, w * 4, static_cast<UINT>(a_out.px.size()), a_out.px.data());
		}
		if (FAILED(hr)) {
			a_error = Why(hr);
			return false;
		}
		return true;
	}

	namespace
	{
		// (our picture thread only)
		std::string g_heldKey;
		bake::Image g_held;
	}

	void PutAway()
	{
		g_heldKey.clear();
		g_held = {};
	}

	bool Make(const std::wstring& a_picture, float a_aspect, bake::Fit a_fit, int a_turn, bool a_sideways, int a_size, const bake::Nudge& a_nudge,
		bool a_white, bake::Texture& a_out, std::string& a_error)
	{
		const auto      path = Locate(a_picture);
		std::error_code ec;
		const auto      bytes = fs::file_size(path, ec);
		if (ec) {
			a_error = "the file isn't there";
			return false;
		}
		const auto changed = fs::last_write_time(path, ec).time_since_epoch().count();
		auto       key = std::format("1|{}|{}|{}|{:.4f}|{}|{}|{}|{}", Narrow(LowerW(fs::absolute(path, ec).wstring())), bytes, changed, a_aspect,
			static_cast<int>(a_fit), a_turn, a_sideways ? 1 : 0, a_size);
		if (a_nudge != bake::Nudge{}) {  // (the others keep the names they had)
			key += std::format("|{}|{}|{}", a_nudge.x, a_nudge.y, a_nudge.zoom);
		}
		if (a_white) {
			key += "|white";
		}
		const auto cached = CacheFolder().empty() ? fs::path() : CacheFolder() / std::format(L"{:016x}.ptc", bake::Hash(key));

		std::vector<std::uint8_t> data;
		if (!cached.empty() && ReadAll(cached, data) && bake::Unpack(data, a_out)) {
			fs::last_write_time(cached, fs::file_time_type::clock::now(), ec);  // (used: not the next one to go)
			return true;
		}
		bake::Image img;
		bool        keep = true;
		const auto  which = std::format("{}|{}|{}|{}", Narrow(path.wstring()), bytes, changed, a_size);
		if (which == g_heldKey) {
			img = g_held;
			keep = false;  // being moved about right now: where it ends up is kept the next time it's loaded
		} else {
			PutAway();
			// (moved or zoomed: more of it, as only a part may show)
			const int most = a_nudge == bake::Nudge{} ? a_size * 2 : std::max(a_size * 2, std::min(a_size * 4, 4096));
			if (!Decode(path, most, img, a_error)) {
				return false;
			}
			if (a_nudge != bake::Nudge{}) {
				g_heldKey = which;
				g_held = img;
			}
		}
		a_out = bake::Make(std::move(img), a_aspect, a_fit, a_turn, a_sideways, a_size, a_nudge, a_white);
		if (keep && !cached.empty()) {
			data = bake::Pack(a_out);
			auto part = cached;
			part += L".tmp";
			{
				std::ofstream file(part, std::ios::binary);
				file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
			}
			fs::rename(part, cached, ec);
		}
		return true;
	}

	bool ReadFinish(const std::string& a_file, bake::Texture& a_out, std::string& a_error)
	{
		std::ifstream in(fs::path(L"Data\\Textures\\PictureThis\\Frames") / Widen(a_file), std::ios::binary);
		if (!in) {
			a_error = "the file isn't there";
			return false;
		}
		const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		if (!bake::ReadDds(bytes, a_out)) {
			a_error = "not a DXT1 .dds";
			return false;
		}
		return true;
	}

	void TrimCache()
	{
		if (CacheFolder().empty()) {
			return;
		}
		struct File
		{
			fs::file_time_type when;
			std::uintmax_t     size;
			fs::path           path;
		};
		std::vector<File> all;
		std::uintmax_t    total = 0;
		std::error_code   ec;
		for (fs::directory_iterator it(CacheFolder(), ec), end; !ec && it != end; it.increment(ec)) {
			std::error_code e;
			const auto      size = it->file_size(e);
			const auto      ext = it->path().extension();
			if (!e && (ext == L".ptc" || ext == L".tmp")) {
				all.push_back({ it->last_write_time(e), size, it->path() });
				total += size;
			}
		}
		std::ranges::sort(all, {}, &File::when);
		constexpr std::uintmax_t most = 512ull << 20;
		for (const auto& f : all) {
			if (total <= most) {
				break;
			}
			if (fs::remove(f.path, ec)) {
				total -= f.size;
			}
		}
	}
}
