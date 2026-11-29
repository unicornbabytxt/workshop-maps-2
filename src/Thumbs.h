#pragma once

#include <filesystem>

// Reads a picture (jpg or png), crops it to the shape of outW x outH around the middle, shrinks it to that
// size and saves it as a jpg. Small pictures are what the map lists draw, so dozens can be loaded at once.
// Returns false if the picture can't be read or the small copy can't be written.
bool MakeSmallPicture(const std::filesystem::path& from, const std::filesystem::path& to, int outW, int outH);
