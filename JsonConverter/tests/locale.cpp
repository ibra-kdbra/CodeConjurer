#include "ccdJsonpp/JsonPP.h"

#include <cassert>
#include <clocale>
#include <iostream>
#include <string>

int main()
{
	for (auto locale : {"de_DE.UTF-8", "de_DE.utf8", "German_Germany.1252", "fr_FR.UTF-8", ""}) {
		if (std::setlocale(LC_NUMERIC, locale) && std::string(std::localeconv()->decimal_point) == ",")
			break;
	}
	if (std::string(std::localeconv()->decimal_point) != ",") {
		std::cerr << "No comma-decimal locale installed\n";
		return 77;
	}

	const std::string expected = std::setlocale(LC_NUMERIC, nullptr);
	const auto object = ccd::Json::objectFromString(R"({"decimal":1.25,"integer":7,"array":[-2.5]})");
	assert(expected == std::setlocale(LC_NUMERIC, nullptr));
	assert(object["decimal"].toDouble() == 1.25);
	assert(object["integer"].toInt() == 7);
	assert(object["array"][0].toDouble() == -2.5);

	const auto array = ccd::Json::arrayFromString(R"([2.75,{"decimal":-0.5}])");
	assert(expected == std::setlocale(LC_NUMERIC, nullptr));
	assert(array[0].toDouble() == 2.75);
	assert(array[1]["decimal"].toDouble() == -0.5);
}
