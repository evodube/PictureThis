#include "Files.h"

#include "Settings.h"
#include "Text.h"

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

	std::vector<Picture> List()
	{
		const auto           root = Settings::Get().PicturesFolder();
		std::vector<Picture> out;
		std::error_code      ec;
		fs::create_directories(root, ec);
		ec.clear();
		for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
			std::error_code fileError;
			if (!it->is_regular_file(fileError) || std::ranges::find(kTypes, LowerW(it->path().extension().wstring())) == kTypes.end()) {
				continue;
			}
			const auto path = it->path().lexically_relative(root);
			out.push_back({ path.wstring(), Narrow(path.stem().wstring()), Narrow(path.parent_path().wstring()) });
		}
		if (ec) {
			log::warn("reading the pictures folder: {}", ec.message());
		}
		// as Explorer sorts them: picture2 before picture10
		std::ranges::sort(out, [](const Picture& a, const Picture& b) { return ::StrCmpLogicalW(a.path.c_str(), b.path.c_str()) < 0; });
		log::info("{} pictures in '{}'", out.size(), Narrow(root.wstring()));
		return out;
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

	bool Make(const std::wstring& a_picture, float a_aspect, bake::Fit a_fit, int a_turn, bool a_sideways, int a_size, bake::Texture& a_out,
		std::string& a_error)
	{
		const auto      path = Settings::Get().PicturesFolder() / a_picture;
		std::error_code ec;
		const auto      bytes = fs::file_size(path, ec);
		if (ec) {
			a_error = "the file isn't there";
			return false;
		}
		const auto changed = fs::last_write_time(path, ec).time_since_epoch().count();
		const auto key = std::format("1|{}|{}|{}|{:.4f}|{}|{}|{}|{}", Narrow(LowerW(fs::absolute(path, ec).wstring())), bytes, changed, a_aspect,
			static_cast<int>(a_fit), a_turn, a_sideways ? 1 : 0, a_size);
		const auto cached = CacheFolder().empty() ? fs::path() : CacheFolder() / std::format(L"{:016x}.ptc", bake::Hash(key));

		std::vector<std::uint8_t> data;
		if (!cached.empty() && ReadAll(cached, data) && bake::Unpack(data, a_out)) {
			fs::last_write_time(cached, fs::file_time_type::clock::now(), ec);  // (used: not the next one to go)
			return true;
		}
		bake::Image img;
		if (!Decode(path, a_size * 2, img, a_error)) {
			return false;
		}
		a_out = bake::Make(std::move(img), a_aspect, a_fit, a_turn, a_sideways, a_size);
		if (!cached.empty()) {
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
