#include "Thumbs.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <vector>

// stb_image and stb_image_write are public domain single-file libraries: https://github.com/nothings/stb
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 4096
#include "stb/stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb/stb_image_write.h"

namespace
{
	void AppendBytes(void* context, void* data, int size)
	{
		auto* out = static_cast<std::vector<unsigned char>*>(context);
		const auto* bytes = static_cast<const unsigned char*>(data);
		out->insert(out->end(), bytes, bytes + size);
	}
}

bool MakeSmallPicture(const std::filesystem::path& from, const std::filesystem::path& to, int outW, int outH)
{
	if (outW < 1 || outH < 1) return false;

	std::vector<unsigned char> file;
	{
		std::ifstream in(from, std::ios::binary);
		if (!in) return false;
		in.seekg(0, std::ios::end);
		const std::streamoff size = in.tellg();
		if (size <= 0 || size > 8 * 1024 * 1024) return false;
		in.seekg(0, std::ios::beg);
		file.resize(static_cast<size_t>(size));
		in.read(reinterpret_cast<char*>(file.data()), size);
		if (!in) return false;
	}

	int w = 0, h = 0, channels = 0;
	if (!stbi_info_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &channels)) return false;
	if (w < 1 || h < 1 || w > 4096 || h > 4096) return false;   // 4096 x 4096 is 48 MB unpacked, and three can be going at once
	unsigned char* pixels = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &channels, 3);
	if (!pixels) return false;

	// The biggest box with the wanted shape that fits inside the picture, centred.
	int cropW = w, cropH = static_cast<int>(static_cast<long long>(w) * outH / outW);
	if (cropH > h)
	{
		cropH = h;
		cropW = static_cast<int>(static_cast<long long>(h) * outW / outH);
	}
	cropW = (std::max)(1, (std::min)(cropW, w));
	cropH = (std::max)(1, (std::min)(cropH, h));
	const int left = (w - cropW) / 2, top = (h - cropH) / 2;

	// Every shrunk pixel is the average of the block of big pixels it covers.
	std::vector<unsigned char> shrunk(static_cast<size_t>(outW) * outH * 3);
	for (int y = 0; y < outH; ++y)
	{
		const int y0 = top + static_cast<int>(static_cast<long long>(y) * cropH / outH);
		const int y1 = (std::min)(top + cropH, (std::max)(y0 + 1, top + static_cast<int>(static_cast<long long>(y + 1) * cropH / outH)));
		for (int x = 0; x < outW; ++x)
		{
			const int x0 = left + static_cast<int>(static_cast<long long>(x) * cropW / outW);
			const int x1 = (std::min)(left + cropW, (std::max)(x0 + 1, left + static_cast<int>(static_cast<long long>(x + 1) * cropW / outW)));
			std::uint64_t sum[3] = { 0, 0, 0 };
			for (int sy = y0; sy < y1; ++sy)
			{
				const unsigned char* row = pixels + (static_cast<size_t>(sy) * w + x0) * 3;
				for (int sx = x0; sx < x1; ++sx, row += 3)
				{
					sum[0] += row[0];
					sum[1] += row[1];
					sum[2] += row[2];
				}
			}
			const std::uint64_t count = static_cast<std::uint64_t>(y1 - y0) * static_cast<std::uint64_t>(x1 - x0);
			unsigned char* out = shrunk.data() + (static_cast<size_t>(y) * outW + x) * 3;
			for (int c = 0; c < 3; ++c) out[c] = static_cast<unsigned char>(count ? sum[c] / count : 0);
		}
	}
	stbi_image_free(pixels);

	std::vector<unsigned char> jpg;
	if (!stbi_write_jpg_to_func(AppendBytes, &jpg, outW, outH, 3, shrunk.data(), 88) || jpg.empty()) return false;

	// Written under a temporary name first, so a half-written file never looks like a finished picture.
	std::filesystem::path part = to;
	part += ".part";
	{
		std::ofstream out(part, std::ios::binary | std::ios::trunc);
		if (!out) return false;
		out.write(reinterpret_cast<const char*>(jpg.data()), static_cast<std::streamsize>(jpg.size()));
		if (!out) return false;
	}
	std::error_code ec;
	std::filesystem::remove(to, ec);
	std::filesystem::rename(part, to, ec);
	if (ec)
	{
		std::filesystem::remove(part, ec);
		return false;
	}
	return true;
}
