#include "RingShape.h"

#include <algorithm>
#include <cmath>

namespace ring
{
	namespace
	{
		const float kDegrees = 3.14159265f / 180.f;
		const float kSlit = 0.05f;      // half the width of the cuts that split the band into four
		const int kCellsPerQuarter = 16;
		const int kMaxDepth = 4;        // how many times a part-covered piece is halved before its edge is traced

		float Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
		Vec Sub(const Vec& a, const Vec& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }

		// A spot inside one cell of the band: how far along it (0 to 1) and how far across (0 = inner edge, 1 = outer edge).
		struct Spot { float along, across; };

		struct Band
		{
			float inner, outer;
			float innerTrim, outerTrim;   // degrees the slits take off each end of the two edges
			bool hollow;                  // false once the band has closed into a disc

			// Where a spot of a quarter (0 to 3) is on the floor, in ball sizes from the middle of the ring.
			void At(int quarter, const Spot& s, float& x, float& y) const
			{
				const float base = 90.f * (float)quarter;
				const float o = (base + outerTrim + s.along * (90.f - 2.f * outerTrim)) * kDegrees;
				const float ox = std::cos(o) * outer, oy = std::sin(o) * outer;
				float ix, iy;
				if (hollow)
				{
					const float i = (base + innerTrim + s.along * (90.f - 2.f * innerTrim)) * kDegrees;
					ix = std::cos(i) * inner; iy = std::sin(i) * inner;
				}
				else
				{
					// Every inner point is the corner where two slits meet.
					const float corner = (base + 45.f) * kDegrees;
					ix = std::cos(corner) * kSlit * 1.4142f; iy = std::sin(corner) * kSlit * 1.4142f;
				}
				x = ix + (ox - ix) * s.across;
				y = iy + (oy - iy) * s.across;
			}
		};

		// A box together with where the camera is in the box's own directions, worked out once per picture.
		struct Blocker { const Box* box; float start[3]; };

		struct Builder
		{
			const Scene& scene;
			const Band& band;
			const std::function<void(const Piece&)>& emit;
			std::vector<Blocker> boxes;   // only the ones that could cover some of the ring
			// The cell being worked on, as its four corners on the floor: inner start, inner end, outer end, outer start.
			// A cell is treated as flat with straight sides, and everything inside it is measured between these
			// corners. That way the smaller pieces a cell is cut into always meet exactly, with no hairline gaps.
			float cellX[4] = {}, cellY[4] = {};

			Builder(const Scene& s, const Band& b, const std::function<void(const Piece&)>& e) : scene(s), band(b), emit(e) {}

			void Flat(const Spot& s, float& x, float& y) const
			{
				const float innerX = cellX[0] + (cellX[1] - cellX[0]) * s.along, innerY = cellY[0] + (cellY[1] - cellY[0]) * s.along;
				const float outerX = cellX[3] + (cellX[2] - cellX[3]) * s.along, outerY = cellY[3] + (cellY[2] - cellY[3]) * s.along;
				x = innerX + (outerX - innerX) * s.across;
				y = innerY + (outerY - innerY) * s.across;
			}

			Vec World(const Spot& s) const
			{
				float x, y;
				Flat(s, x, y);
				return { scene.ball.x + x * scene.ballRadius, scene.ball.y + y * scene.ballRadius, scene.floorZ };
			}

			bool Seen(const Spot& s) const { return !HiddenBy(World(s)); }
			bool HiddenBy(const Vec& point) const;

			// The spot where the ring goes from seen to hidden, between a seen spot and a hidden one.
			Spot Edge(Spot seen, Spot hidden) const
			{
				for (int i = 0; i < 8; ++i)
				{
					const Spot mid{ (seen.along + hidden.along) * 0.5f, (seen.across + hidden.across) * 0.5f };
					if (Seen(mid)) seen = mid; else hidden = mid;
				}
				return seen;
			}

			float Distance(const Spot& a, const Spot& b) const
			{
				float ax, ay, bx, by;
				Flat(a, ax, ay);
				Flat(b, bx, by);
				return std::hypot(ax - bx, ay - by);
			}

			void Cell(float along0, float along1, float across0, float across1, int depth) const
			{
				// Corners, going round: inner start, inner end, outer end, outer start.
				const Spot corner[4] = { { along0, across0 }, { along1, across0 }, { along1, across1 }, { along0, across1 } };
				bool seen[4];
				int seenCount = 0;
				for (int i = 0; i < 4; ++i) { seen[i] = Seen(corner[i]); seenCount += seen[i] ? 1 : 0; }

				const float alongMid = (along0 + along1) * 0.5f, acrossMid = (across0 + across1) * 0.5f;
				if (depth < kMaxDepth)
				{
					// Look at the middle and the middle of each side too, so the tip of something poking in isn't missed.
					const int steps = 2;
					int extraSeen = 0, extraCount = 0;
					for (int a = 0; a <= steps; ++a)
						for (int b = 0; b <= steps; ++b)
						{
							if ((a == 0 || a == steps) && (b == 0 || b == steps)) continue;   // the corners are already done
							++extraCount;
							extraSeen += Seen({ along0 + (along1 - along0) * (float)a / steps, across0 + (across1 - across0) * (float)b / steps }) ? 1 : 0;
						}
					if (seenCount == 0 && extraSeen == 0) return;
					if (seenCount != 4 || extraSeen != extraCount)
					{
						// Partly covered: halve it across its longer side and look closer.
						const float lengthAlong = Distance({ along0, acrossMid }, { along1, acrossMid });
						const float lengthAcross = Distance({ alongMid, across0 }, { alongMid, across1 });
						if (lengthAlong >= lengthAcross)
						{
							Cell(along0, alongMid, across0, across1, depth + 1);
							Cell(alongMid, along1, across0, across1, depth + 1);
						}
						else
						{
							Cell(along0, along1, across0, acrossMid, depth + 1);
							Cell(along0, along1, acrossMid, across1, depth + 1);
						}
						return;
					}
				}
				if (seenCount == 0) return;

				// Walk round the corners. Keep the ones that can be seen, and wherever a side goes from seen to
				// hidden, add the spot where that happens. That traces the covered part's edge as a straight cut.
				Piece piece;
				for (int i = 0; i < 4; ++i)
				{
					const int next = (i + 1) % 4;
					const bool rim = (i == 0 && across0 <= 0.f && band.hollow) || (i == 2 && across1 >= 1.f);
					if (seen[i])
					{
						piece.corner[piece.count] = World(corner[i]);
						piece.rim[piece.count++] = rim;
					}
					if (seen[i] != seen[next])
					{
						const Spot edge = seen[i] ? Edge(corner[i], corner[next]) : Edge(corner[next], corner[i]);
						piece.corner[piece.count] = World(edge);
						piece.rim[piece.count++] = seen[i] ? false : rim;
					}
				}
				if (piece.count >= 3) emit(piece);
			}
		};

		Blocker Prepare(const Box& box, const Vec& camera)
		{
			const Vec fromBox = Sub(camera, box.center);
			return { &box, { Dot(fromBox, box.ahead), Dot(fromBox, box.right), Dot(fromBox, box.up) } };
		}

		// Does the straight line from the camera to the spot pass through the box?
		bool CutsBox(const Blocker& blocker, const Vec& sight)
		{
			const Box& box = *blocker.box;
			const float* start = blocker.start;
			const float step[3] = { Dot(sight, box.ahead), Dot(sight, box.right), Dot(sight, box.up) };
			float enter = 0.f, leave = 1.f;
			for (int axis = 0; axis < 3; ++axis)
			{
				if (std::fabs(step[axis]) < 0.0001f)
				{
					if (start[axis] < box.lo[axis] || start[axis] > box.hi[axis]) return false;
					continue;
				}
				float t0 = (box.lo[axis] - start[axis]) / step[axis], t1 = (box.hi[axis] - start[axis]) / step[axis];
				if (t0 > t1) std::swap(t0, t1);
				enter = (std::max)(enter, t0);
				leave = (std::min)(leave, t1);
				if (enter > leave) return false;
			}
			return true;
		}

		// Does the straight line from the camera to the spot pass through the ball?
		bool CutsBall(const Scene& scene, const Vec& sight, float length2)
		{
			const float block = scene.ballRadius * 0.97f;
			const Vec toBall = Sub(scene.ball, scene.camera);
			const float along = std::clamp(Dot(toBall, sight) / length2, 0.f, 1.f);
			const Vec miss{ toBall.x - sight.x * along, toBall.y - sight.y * along, toBall.z - sight.z * along };
			return Dot(miss, miss) < block * block;
		}

		bool Builder::HiddenBy(const Vec& point) const
		{
			const Vec sight = Sub(point, scene.camera);
			const float length2 = Dot(sight, sight);
			if (length2 < 1.f) return false;
			if (CutsBall(scene, sight, length2)) return true;
			for (const Blocker& blocker : boxes)
				if (CutsBox(blocker, sight)) return true;
			return false;
		}

		// Can this box cover any part of a ring of the given size around "middle"? Errs on the side of yes.
		bool MightCover(const Box& box, const Vec& camera, const Vec& middle, float ringRadius)
		{
			// The box's own middle and how far its corners reach from it.
			const float mid[3] = { (box.lo[0] + box.hi[0]) * 0.5f, (box.lo[1] + box.hi[1]) * 0.5f, (box.lo[2] + box.hi[2]) * 0.5f };
			const float half[3] = { (box.hi[0] - box.lo[0]) * 0.5f, (box.hi[1] - box.lo[1]) * 0.5f, (box.hi[2] - box.lo[2]) * 0.5f };
			const Vec center{ box.center.x + box.ahead.x * mid[0] + box.right.x * mid[1] + box.up.x * mid[2],
			                  box.center.y + box.ahead.y * mid[0] + box.right.y * mid[1] + box.up.y * mid[2],
			                  box.center.z + box.ahead.z * mid[0] + box.right.z * mid[1] + box.up.z * mid[2] };
			const float reach = std::sqrt(half[0] * half[0] + half[1] * half[1] + half[2] * half[2]);

			const Vec toBox = Sub(center, camera), toRing = Sub(middle, camera);
			const float boxFar = std::sqrt(Dot(toBox, toBox)), ringFar = std::sqrt(Dot(toRing, toRing));
			if (boxFar - reach > ringFar + ringRadius) return false;                 // the whole box is behind the ring
			if (boxFar <= reach * 1.05f || ringFar <= ringRadius * 1.05f) return true;   // the camera is right on top of one of them
			const float between = std::acos(std::clamp(Dot(toBox, toRing) / (boxFar * ringFar), -1.f, 1.f));
			return between <= std::asin(reach / boxFar) + std::asin(ringRadius / ringFar) + 0.02f;
		}
	}

	void BandSize(float height, float& inner, float& outer)
	{
		struct Size { float height, inner, outer; };
		static const Size sizes[] = {
			{   93.f, 0.847f, 0.903f }, {  200.f, 0.783f, 0.866f }, {  350.f, 0.686f, 0.798f }, { 500.f, 0.578f, 0.718f },
			{  750.f, 0.349f, 0.553f }, { 1000.f, 0.000f, 0.250f }, { 1500.f, 0.000f, 0.190f } };
		const int count = (int)(sizeof(sizes) / sizeof(sizes[0]));
		inner = sizes[count - 1].inner;
		outer = sizes[count - 1].outer;
		if (height <= sizes[0].height) { inner = sizes[0].inner; outer = sizes[0].outer; return; }
		for (int i = 1; i < count; ++i)
			if (height <= sizes[i].height)
			{
				const float t = (height - sizes[i - 1].height) / (sizes[i].height - sizes[i - 1].height);
				inner = sizes[i - 1].inner + t * (sizes[i].inner - sizes[i - 1].inner);
				outer = sizes[i - 1].outer + t * (sizes[i].outer - sizes[i - 1].outer);
				return;
			}
	}

	void AddCar(Scene& scene, const Vec& center, const Vec& ahead, const Vec& right, const Vec& up, const Vec& offset, const Vec& halfSize)
	{
		// The hitbox as the game gives it. If it looks wrong, fall back to an ordinary car.
		Vec half = halfSize, off = offset;
		if (half.x > 90.f) { half.x *= 0.5f; half.y *= 0.5f; half.z *= 0.5f; }   // some versions hand back the full size
		if (half.x < 40.f || half.x > 90.f || half.y < 25.f || half.y > 60.f || half.z < 10.f || half.z > 35.f ||
		    std::fabs(off.x) > 40.f || std::fabs(off.z) > 40.f)
		{
			half = { 59.f, 42.f, 18.f };
			off = { 13.9f, 0.f, 20.8f };
		}
		const float back = off.x - half.x, front = off.x + half.x;
		const float bottom = off.z - half.z, top = off.z + half.z;
		const float length = front - back, height = top - bottom;

		Box body;
		body.center = center; body.ahead = ahead; body.right = right; body.up = up;
		body.lo[0] = back;     body.hi[0] = front;
		body.lo[1] = -half.y;  body.hi[1] = half.y;
		body.lo[2] = (std::min)(bottom, -19.f);       // the wheels reach down below the hitbox, to the floor
		body.hi[2] = bottom + height * 0.62f;         // about the height of the hood and trunk
		scene.boxes.push_back(body);

		Box cabin = body;
		cabin.lo[0] = back + length * 0.04f;  cabin.hi[0] = back + length * 0.58f;
		cabin.lo[1] = -half.y * 0.84f;        cabin.hi[1] = half.y * 0.84f;
		cabin.lo[2] = body.hi[2] - 1.f;       cabin.hi[2] = top;
		scene.boxes.push_back(cabin);
	}

	bool Hidden(const Scene& scene, const Vec& point)
	{
		const Vec sight = Sub(point, scene.camera);
		const float length2 = Dot(sight, sight);
		if (length2 < 1.f) return false;
		if (CutsBall(scene, sight, length2)) return true;
		for (const Box& box : scene.boxes)
			if (CutsBox(Prepare(box, scene.camera), sight)) return true;
		return false;
	}

	void Build(const Scene& scene, float inner, float outer, const std::function<void(const Piece&)>& emit)
	{
		if (outer <= kSlit * 1.6f || scene.ballRadius < 1.f) return;
		Band band;
		band.inner = inner;
		band.outer = outer;
		band.hollow = inner > kSlit * 1.6f;
		band.outerTrim = std::asin(kSlit / outer) / kDegrees;
		band.innerTrim = band.hollow ? std::asin(kSlit / inner) / kDegrees : 0.f;

		Builder builder(scene, band, emit);
		const Vec middle{ scene.ball.x, scene.ball.y, scene.floorZ };
		for (const Box& box : scene.boxes)
			if (MightCover(box, scene.camera, middle, scene.ballRadius * outer))
				builder.boxes.push_back(Prepare(box, scene.camera));

		for (int quarter = 0; quarter < 4; ++quarter)
			for (int i = 0; i < kCellsPerQuarter; ++i)
			{
				const float start = (float)i / kCellsPerQuarter, end = (float)(i + 1) / kCellsPerQuarter;
				band.At(quarter, { start, 0.f }, builder.cellX[0], builder.cellY[0]);
				band.At(quarter, { end, 0.f }, builder.cellX[1], builder.cellY[1]);
				band.At(quarter, { end, 1.f }, builder.cellX[2], builder.cellY[2]);
				band.At(quarter, { start, 1.f }, builder.cellX[3], builder.cellY[3]);
				builder.Cell(0.f, 1.f, 0.f, 1.f, 0);
			}
	}
}
