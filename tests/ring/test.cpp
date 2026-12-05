// Checks the ball ring's shape without the game: the pieces it hands back must cover what can be seen of
// the band and nothing that is behind the ball or a car.
//
//   test            runs the checks
//   test picture    also writes ring_*.ppm, a rough drawing of each scene to look at
#include "../../src/RingShape.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using ring::Vec;

namespace
{
	const float kPi = 3.14159265f;
	int failures = 0;

	void Check(bool ok, const std::string& what)
	{
		if (!ok) { ++failures; std::printf("  FAIL: %s\n", what.c_str()); }
	}

	// A car standing flat on the floor, turned by "yaw" degrees.
	void AddCarAt(ring::Scene& scene, float x, float y, float floorZ, float yaw, Vec offset, Vec half)
	{
		const float a = yaw * kPi / 180.f;
		const Vec ahead{ std::cos(a), std::sin(a), 0.f }, right{ -std::sin(a), std::cos(a), 0.f }, up{ 0.f, 0.f, 1.f };
		ring::AddCar(scene, { x, y, floorZ + 17.f }, ahead, right, up, offset, half);
	}

	bool InPiece(const ring::Piece& p, float x, float y, float slack)
	{
		// Corners go round one way, so the spot must be on the same side of every edge.
		float sign = 0.f;
		for (int i = 0; i < p.count; ++i)
		{
			const Vec& a = p.corner[i];
			const Vec& b = p.corner[(i + 1) % p.count];
			const float ex = b.x - a.x, ey = b.y - a.y, len = std::hypot(ex, ey);
			if (len < 1e-5f) continue;
			const float side = (ex * (y - a.y) - ey * (x - a.x)) / len;
			if (std::fabs(side) <= slack) continue;
			if (sign == 0.f) sign = side > 0.f ? 1.f : -1.f;
			else if ((side > 0.f ? 1.f : -1.f) != sign) return false;
		}
		return true;
	}

	struct Result { std::vector<ring::Piece> pieces; float inner = 0.f, outer = 0.f; };

	Result Run(const ring::Scene& scene)
	{
		Result r;
		ring::BandSize(scene.ball.z - scene.floorZ, r.inner, r.outer);
		ring::Build(scene, r.inner, r.outer, [&](const ring::Piece& p) { r.pieces.push_back(p); });
		return r;
	}

	// Is this spot on the floor part of the band (ignoring what covers it)?
	bool OnBand(const ring::Scene& scene, const Result& r, float px, float py)
	{
		const float x = (px - scene.ball.x) / scene.ballRadius, y = (py - scene.ball.y) / scene.ballRadius;
		const float far = std::hypot(x, y);
		if (far > r.outer || far < r.inner) return false;
		return std::fabs(x) > 0.05f && std::fabs(y) > 0.05f;   // not in one of the four slits
	}

	void CheckScene(const char* name, const ring::Scene& scene, bool picture)
	{
		const Result r = Run(scene);
		std::mt19937 rng(12345);
		std::uniform_real_distribution<float> unit(-1.f, 1.f);

		// Every corner handed back must be somewhere that can be seen.
		int hiddenCorners = 0;
		for (const ring::Piece& p : r.pieces)
		{
			if (p.count < 3 || p.count > 8) Check(false, std::string(name) + ": piece with a bad corner count");
			for (int i = 0; i < p.count; ++i) hiddenCorners += ring::Hidden(scene, p.corner[i]) ? 1 : 0;
		}
		Check(hiddenCorners == 0, std::string(name) + ": " + std::to_string(hiddenCorners) + " corners are behind something");

		// Throw darts at the band. Each one should be painted exactly when it can be seen. Small slips right at
		// the edge of a car or the ball are fine; anything further in is a real mistake.
		int darts = 0, wrong = 0, painted = 0, deepWrong = 0;
		for (int i = 0; i < 400000; ++i)
		{
			const float px = scene.ball.x + unit(rng) * r.outer * scene.ballRadius;
			const float py = scene.ball.y + unit(rng) * r.outer * scene.ballRadius;
			if (!OnBand(scene, r, px, py)) continue;
			++darts;
			const bool seen = !ring::Hidden(scene, { px, py, scene.floorZ });
			bool paint = false;
			for (const ring::Piece& p : r.pieces)
				if (InPiece(p, px, py, 0.f)) { paint = true; break; }
			painted += paint ? 1 : 0;
			if (seen == paint) continue;
			++wrong;
			// Is there a change from seen to hidden within a unit and a half of here?
			bool nearEdge = false;
			for (int d = 0; d < 16 && !nearEdge; ++d)
				for (float reach : { 0.75f, 1.5f })
				{
					const float a = (float)d / 16.f * 2.f * kPi;
					const float qx = px + std::cos(a) * reach, qy = py + std::sin(a) * reach;
					if (!OnBand(scene, r, qx, qy) || ring::Hidden(scene, { qx, qy, scene.floorZ }) == seen) { nearEdge = true; break; }
				}
			if (!nearEdge) ++deepWrong;
		}
		const float wrongShare = darts ? 100.f * (float)wrong / (float)darts : 0.f;
		std::printf("%-28s pieces %4d   painted %5.1f%%   off by a hair %.2f%%   real mistakes %d\n",
			name, (int)r.pieces.size(), darts ? 100.f * (float)painted / (float)darts : 0.f, wrongShare, deepWrong);
		Check(darts > 1000, std::string(name) + ": too few darts landed on the band");
		Check(deepWrong == 0, std::string(name) + ": painted or left out the wrong part of the ring");
		Check(wrongShare < 1.5f, std::string(name) + ": too much slack at the edges");

		if (!picture) return;
		// A rough drawing from the camera: floor grey, ball and cars dark, the ring pieces white. The pieces
		// are painted on top of everything, the way the game does it, so any white on a car shows up.
		const int w = 640, h = 400;
		Vec look{ scene.ball.x - scene.camera.x, scene.ball.y - scene.camera.y, (scene.floorZ + scene.ball.z) * 0.5f - scene.camera.z };
		const float lookLen = std::sqrt(look.x * look.x + look.y * look.y + look.z * look.z);
		look = { look.x / lookLen, look.y / lookLen, look.z / lookLen };
		Vec side{ -look.y, look.x, 0.f };
		const float sideLen = std::hypot(side.x, side.y);
		side = { side.x / sideLen, side.y / sideLen, 0.f };
		const Vec upv{ side.y * look.z - side.z * look.y, side.z * look.x - side.x * look.z, side.x * look.y - side.y * look.x };
		std::string out = "P6\n" + std::to_string(w) + " " + std::to_string(h) + "\n255\n";
		int onCar = 0;
		for (int py = 0; py < h; ++py)
			for (int px = 0; px < w; ++px)
			{
				const float sx = ((float)px - w * 0.5f) / (w * 0.5f) * 0.9f, sy = (h * 0.5f - (float)py) / (w * 0.5f) * 0.9f;
				const Vec dir{ look.x + side.x * sx - upv.x * sy, look.y + side.y * sx - upv.y * sy, look.z + side.z * sx - upv.z * sy };
				unsigned char c[3] = { 40, 44, 60 };   // sky
				bool ringHere = false, coverHere = false;
				if (dir.z < -1e-4f)
				{
					const float t = (scene.floorZ - scene.camera.z) / dir.z;
					const Vec floor{ scene.camera.x + dir.x * t, scene.camera.y + dir.y * t, scene.floorZ };
					c[0] = c[1] = c[2] = 95;
					coverHere = ring::Hidden(scene, floor);
					for (const ring::Piece& p : r.pieces)
						if (InPiece(p, floor.x, floor.y, 0.f)) { ringHere = true; break; }
				}
				else
				{
					// Looking above the horizon: only the ball or a car can be here.
					const Vec farPoint{ scene.camera.x + dir.x * 5000.f, scene.camera.y + dir.y * 5000.f, scene.camera.z + dir.z * 5000.f };
					coverHere = ring::Hidden(scene, farPoint);
				}
				if (coverHere) { c[0] = 30; c[1] = 40; c[2] = 150; }
				if (ringHere) { c[0] = c[1] = c[2] = 255; if (coverHere) { c[0] = 255; c[1] = 0; c[2] = 0; ++onCar; } }
				out.append((const char*)c, 3);
			}
		std::ofstream(std::string("ring_") + name + ".ppm", std::ios::binary) << out;
		std::printf("  drawing: ring_%s.ppm, white pixels on top of a car or the ball: %d\n", name, onCar);
	}
}

int main(int argc, char** argv)
{
	const bool picture = argc > 1 && std::strcmp(argv[1], "picture") == 0;
	const Vec octaneOffset{ 13.88f, 0.f, 20.75f }, octaneHalf{ 59.0f, 42.1f, 18.08f };
	const Vec mercOffset{ 11.38f, 0.f, 21.5f }, mercHalf{ 60.36f, 38.36f, 20.83f };
	const float floorZ = 1200.f;   // a raised floor, like a workshop map

	// The band sizes at a few heights.
	{
		float inner, outer;
		ring::BandSize(93.f, inner, outer);
		Check(std::fabs(inner - 0.847f) < 0.001f && std::fabs(outer - 0.903f) < 0.001f, "band size with the ball on the floor");
		ring::BandSize(5000.f, inner, outer);
		Check(inner == 0.f && std::fabs(outer - 0.19f) < 0.001f, "band size with the ball very high");
	}

	// Nothing in the way: the whole band is painted, in plain four-cornered pieces.
	{
		ring::Scene scene;
		scene.floorZ = floorZ;
		scene.ball = { 0.f, 0.f, floorZ + 2000.f };
		scene.camera = { -400.f, 0.f, floorZ + 150.f };
		const Result r = Run(scene);
		Check((int)r.pieces.size() == 64, "open floor gives 64 pieces, got " + std::to_string(r.pieces.size()));
		CheckScene("open_floor", scene, picture);
	}

	struct Setup { const char* name; float ballX, ballY, ballUp, carYaw, camHeight; bool merc; bool second; };
	const Setup setups[] = {
		{ "ball_low_ahead",      180.f,   0.f,   93.f,   0.f, 127.f, false, false },
		{ "ball_on_car",          20.f,   0.f,  150.f,   0.f, 127.f, false, false },
		{ "ball_beside_car",      40.f,  95.f,  300.f,   0.f, 127.f, true,  false },
		{ "car_turned",          120.f, -60.f,  400.f,  35.f, 127.f, true,  false },
		{ "ball_high",           150.f,  30.f,  900.f, -20.f, 110.f, false, false },
		{ "ball_very_high",       60.f,  10.f, 1400.f,  10.f, 127.f, true,  false },
		{ "two_cars",            200.f,  40.f,  250.f,  15.f, 140.f, false, true  },
		{ "camera_low",          160.f, -20.f,  200.f,   0.f,  60.f, true,  false },
		{ "ball_behind_car",    -150.f,  30.f,  350.f,   0.f, 127.f, false, false },
	};
	for (const Setup& s : setups)
	{
		ring::Scene scene;
		scene.floorZ = floorZ;
		scene.ball = { s.ballX, s.ballY, floorZ + s.ballUp };
		const float a = s.carYaw * kPi / 180.f;
		scene.camera = { -280.f * std::cos(a), -280.f * std::sin(a), floorZ + s.camHeight };
		AddCarAt(scene, 0.f, 0.f, floorZ, s.carYaw, s.merc ? mercOffset : octaneOffset, s.merc ? mercHalf : octaneHalf);
		if (s.second) AddCarAt(scene, s.ballX - 20.f, s.ballY + 110.f, floorZ, 200.f, octaneOffset, octaneHalf);
		CheckScene(s.name, scene, picture);
	}

	// A car that is nowhere near the ring must not change anything.
	{
		ring::Scene scene;
		scene.floorZ = floorZ;
		scene.ball = { 0.f, 0.f, floorZ + 2000.f };
		scene.camera = { -400.f, 0.f, floorZ + 150.f };
		AddCarAt(scene, 0.f, 900.f, floorZ, 0.f, octaneOffset, octaneHalf);
		Check((int)Run(scene).pieces.size() == 64, "a far away car leaves the ring alone");
	}

	// Odd hitbox numbers fall back to an ordinary car instead of a giant or empty box.
	{
		ring::Scene scene;
		AddCarAt(scene, 0.f, 0.f, 0.f, 0.f, { 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f });
		Check(scene.boxes.size() == 2 && scene.boxes[0].hi[0] - scene.boxes[0].lo[0] > 100.f, "empty hitbox falls back to a normal size");
		ring::Scene full;
		AddCarAt(full, 0.f, 0.f, 0.f, 0.f, octaneOffset, { 118.f, 84.2f, 36.16f });
		Check(std::fabs((full.boxes[0].hi[0] - full.boxes[0].lo[0]) - 118.f) < 0.5f, "a full-size hitbox is halved");
	}

	if (failures) { std::printf("\n%d check(s) failed\n", failures); return 1; }
	std::printf("\nring checks passed\n");
	return 0;
}
