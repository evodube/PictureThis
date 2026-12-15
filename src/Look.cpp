#include "Look.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace pt::look
{
	namespace
	{
		using Bytes = std::vector<std::uint8_t>;

		bool Read(std::istream& a_file, std::uint8_t* a_out, std::size_t a_size)
		{
			return static_cast<bool>(a_file.read(reinterpret_cast<char*>(a_out), static_cast<std::streamsize>(a_size)));
		}

		std::uint32_t Big(const std::uint8_t* a_at, int a_bytes)
		{
			std::uint32_t out = 0;
			for (int i = 0; i < a_bytes; ++i) {
				out = out << 8 | a_at[i];
			}
			return out;
		}

		std::uint32_t Little(const std::uint8_t* a_at, int a_bytes)
		{
			std::uint32_t out = 0;
			for (int i = a_bytes - 1; i >= 0; --i) {
				out = out << 8 | a_at[i];
			}
			return out;
		}

		// a photo taken with the camera on its side (EXIF's 6 and 8: the ones files::Decode turns)
		bool OnItsSide(const Bytes& a_app1)
		{
			if (a_app1.size() < 14 || std::memcmp(a_app1.data(), "Exif\0\0", 6) != 0) {
				return false;
			}
			const auto* tiff = a_app1.data() + 6;
			const auto  size = a_app1.size() - 6;
			const bool  big = tiff[0] == 'M';
			const auto  get = [&](std::size_t a_at, int a_bytes) { return big ? Big(tiff + a_at, a_bytes) : Little(tiff + a_at, a_bytes); };
			const std::size_t at = get(4, 4);
			if (at + 2 > size) {
				return false;
			}
			const auto count = get(at, 2);
			for (std::size_t i = 0; i < count && at + 2 + (i + 1) * 12 <= size; ++i) {
				const auto entry = at + 2 + i * 12;
				if (get(entry, 2) == 274) {
					const auto turn = get(entry + 8, 2);
					return turn == 6 || turn == 8;
				}
			}
			return false;
		}

		bool Jpeg(std::istream& a_file, int& a_w, int& a_h)
		{
			bool side = false;
			a_file.clear();
			a_file.seekg(2);
			for (int segments = 0; segments < 1000; ++segments) {
				std::uint8_t b = 0;
				if (!Read(a_file, &b, 1) || b != 0xFF) {
					return false;
				}
				while (b == 0xFF) {
					if (!Read(a_file, &b, 1)) {
						return false;
					}
				}
				if (b == 0x01 || (b >= 0xD0 && b <= 0xD8)) {
					continue;  // (these have nothing after them)
				}
				std::uint8_t length[2];
				if (b == 0xD9 || b == 0xDA || !Read(a_file, length, 2) || Big(length, 2) < 2) {
					return false;
				}
				const auto size = Big(length, 2) - 2;
				if (b >= 0xC0 && b <= 0xCF && b != 0xC4 && b != 0xC8 && b != 0xCC) {
					std::uint8_t frame[5];
					if (size < 5 || !Read(a_file, frame, 5)) {
						return false;
					}
					a_h = static_cast<int>(Big(frame + 1, 2));
					a_w = static_cast<int>(Big(frame + 3, 2));
					if (side) {
						std::swap(a_w, a_h);
					}
					return true;
				}
				if (b == 0xE1 && !side) {
					Bytes app1(size);
					if (size && !Read(a_file, app1.data(), size)) {
						return false;
					}
					side = OnItsSide(app1);
				} else {
					a_file.seekg(size, std::ios::cur);
				}
			}
			return false;
		}
	}

	bool SizeOf(std::istream& a_file, int& a_w, int& a_h)
	{
		a_w = a_h = 0;
		std::uint8_t head[30]{};
		a_file.read(reinterpret_cast<char*>(head), sizeof(head));
		const auto got = a_file.gcount();
		if (got >= 24 && std::memcmp(head, "\x89PNG\r\n\x1A\n", 8) == 0) {
			a_w = static_cast<int>(std::min(Big(head + 16, 4), 1u << 20));
			a_h = static_cast<int>(std::min(Big(head + 20, 4), 1u << 20));
		} else if (got >= 4 && head[0] == 0xFF && head[1] == 0xD8) {
			if (!Jpeg(a_file, a_w, a_h)) {
				a_w = a_h = 0;
			}
		} else if (got >= 30 && std::memcmp(head, "RIFF", 4) == 0 && std::memcmp(head + 8, "WEBP", 4) == 0) {
			if (std::memcmp(head + 12, "VP8X", 4) == 0) {
				a_w = static_cast<int>(Little(head + 24, 3) + 1);
				a_h = static_cast<int>(Little(head + 27, 3) + 1);
			} else if (std::memcmp(head + 12, "VP8L", 4) == 0 && head[20] == 0x2F) {
				const auto bits = Little(head + 21, 4);
				a_w = static_cast<int>((bits & 0x3FFF) + 1);
				a_h = static_cast<int>((bits >> 14 & 0x3FFF) + 1);
			} else if (std::memcmp(head + 12, "VP8 ", 4) == 0 && std::memcmp(head + 23, "\x9D\x01\x2A", 3) == 0) {
				a_w = static_cast<int>(Little(head + 26, 2) & 0x3FFF);
				a_h = static_cast<int>(Little(head + 28, 2) & 0x3FFF);
			}
		}
		return a_w > 0 && a_h > 0;
	}
}
