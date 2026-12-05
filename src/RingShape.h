#pragma once
// The shape of the ball height ring, worked out with plain maths so it can be tested without the game.
//
// The ring is painted on top of the picture, so anything that should cover it (the ball, a car) has to be
// cut out of it by hand. This file decides which parts of the ring can be seen and hands them back as small
// flat pieces lying on the floor. The plugin only has to put those pieces on the screen.

#include <functional>
#include <vector>

namespace ring
{
	struct Vec { float x = 0.f, y = 0.f, z = 0.f; };

	// A box that blocks the view, like a car body. "lo" and "hi" are how far it reaches from its middle
	// along ahead, right and up.
	struct Box
	{
		Vec center, ahead, right, up;
		float lo[3] = { 0.f, 0.f, 0.f }, hi[3] = { 0.f, 0.f, 0.f };
	};

	struct Scene
	{
		Vec camera;                  // where the picture is seen from
		Vec ball;                    // middle of the ball
		float ballRadius = 92.75f;
		float floorZ = 0.f;          // height of the floor the ring lies on
		std::vector<Box> boxes;      // everything that can cover the ring, apart from the ball
	};

	// One flat piece of the ring that can be seen. The corners go round in order. rim[i] is true when the
	// side from corner i to the next corner is an outside edge of the ring (not a cut made by a car or the ball).
	struct Piece
	{
		Vec corner[8];
		bool rim[8] = {};
		int count = 0;
	};

	// The game's own ring is a thick band that shrinks as the ball goes up. This gives the band's two edges
	// for a ball height, as a fraction of the ball's size. Measured from the game on a normal arena.
	void BandSize(float height, float& inner, float& outer);

	// Adds the boxes that stand in for one car: a low one for the whole body and a shorter, narrower one for
	// the cabin, so the ring isn't cut away in the empty air above the hood. "offset" and "halfSize" are the
	// car's hitbox, measured from the car's middle.
	void AddCar(Scene& scene, const Vec& center, const Vec& ahead, const Vec& right, const Vec& up, const Vec& offset, const Vec& halfSize);

	// True if the ball or a box is between the camera and this spot.
	bool Hidden(const Scene& scene, const Vec& point);

	// Cuts the band into pieces, leaves out what is covered, and calls "emit" for each piece that can be seen.
	void Build(const Scene& scene, float inner, float outer, const std::function<void(const Piece&)>& emit);
}
