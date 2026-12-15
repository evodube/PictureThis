#pragma once

// Every file under a folder, however deep. No game code in here (tests/ runs it).

#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace pt::files
{
	// One folder that can't be read is skipped (and told of in a_problems): the rest are still listed.
	inline std::vector<std::filesystem::path> Walk(const std::filesystem::path& a_root, std::vector<std::pair<std::filesystem::path, std::string>>& a_problems)
	{
		namespace fs = std::filesystem;
		std::vector<fs::path>                         out;
		std::vector<std::pair<fs::path, std::size_t>> folders{ { a_root, 0 } };
		while (!folders.empty()) {
			const auto [folder, depth] = std::move(folders.back());
			folders.pop_back();
			std::error_code ec;
			for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
				std::error_code entry;
				if (it->is_directory(entry)) {
					if (depth < 16) {  // (a link back to a folder above would go round for ever)
						folders.emplace_back(it->path(), depth + 1);
					}
				} else {
					out.push_back(it->path());
				}
			}
			if (ec) {
				a_problems.emplace_back(folder, ec.message());
			}
		}
		return out;
	}
}
