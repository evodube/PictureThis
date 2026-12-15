#pragma once

// A translation file: one flat JSON object, "key": "text". No game code in here (tests/ runs it).

#include <map>
#include <string>
#include <string_view>

namespace pt::lang
{
	using Lines = std::map<std::string, std::string, std::less<>>;

	// UTF-8 or Notepad's "Unicode" (UTF-16 LE). False and a_error ("line 12: ...") if the file has a typo; the lines
	// before it still count.
	bool Parse(std::string_view a_bytes, Lines& a_out, std::string& a_error);
}
