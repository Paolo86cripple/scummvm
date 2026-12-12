/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "texmurphy/overseer/raster.h"

namespace TexMurphy {
namespace Overseer {

// The fillers of the game run the FPU with 24-bit precision, rounding toward
// zero. These give the same results from doubles.
static float down(float f) {
	uint32 b;
	memcpy(&b, &f, 4);
	b--;
	memcpy(&f, &b, 4);
	return f;
}

static float chop(double d) {
	float f = (float)d;
	return fabs((double)f) > fabs(d) ? down(f) : f;
}

static float mul(float a, float b) {
	return chop((double)a * b);
}

static float add(float a, float b) {
	double s = (double)a + b, t = s - a, e = (a - (s - t)) + (b - t);
	float f = chop(s);
	return f == s && f != 0 && ((s > 0 && e < 0) || (s < 0 && e > 0)) ? down(f) : f;
}

static float sub(float a, float b) {
	return add(a, -b);
}

static float inverse(float a) {
	float f = chop(1.0 / a);
	return (double)f * a > 1.0 ? down(f) : f;
}

static int firstPixel(float x) {
	return (int)(x < 0 ? x : add(x, 1.0f));
}

bool Raster::gradients(const ScreenVertex *v, int count, Gradients &g) {
	int a = 0, b = 1, c = 2;
	float area = 0, best = -3.4028235e+38f;
	if (count < 4) {
		area = (float)(((double)v[b].x - v[c].x) * ((double)v[a].y - v[c].y) - ((double)v[a].x - v[c].x) * ((double)v[b].y - v[c].y));
		best = (float)fabs(area);
	} else {
		int at = 0;
		for (int i = 0; i < count; i++) {
			const ScreenVertex &p = v[i], &q = v[(i + 1) % count], &r = v[(i + 2) % count];
			float n = (float)(((double)q.x - r.x) * ((double)p.y - r.y) - ((double)p.x - r.x) * ((double)q.y - r.y));
			if (best < fabs(n)) {
				best = (float)fabs(n);
				area = n;
				at = i;
			}
		}
		a = at;
		b = (at + 1) % count;
		c = (at + 2) % count;
	}
	if (best < 0.5f)
		return false;
	const float f = (float)(1.0 / area), m = -f;
	float z[3], u[3], w[3];
	const ScreenVertex *p[3] = {&v[a], &v[b], &v[c]};
	for (int i = 0; i < 3; i++) {
		z[i] = -p[i]->rhw;
		u[i] = (float)((double)z[i] * p[i]->u);
		w[i] = (float)((double)p[i]->v * z[i]);
	}
	const double ay = (double)p[0]->y - p[2]->y, by = (double)p[1]->y - p[2]->y;
	const double ax = (double)p[0]->x - p[2]->x, bx = (double)p[1]->x - p[2]->x;
	g.zx = (float)((ay * ((double)z[1] - z[2]) - by * ((double)z[0] - z[2])) * f);
	g.zy = (float)((ax * ((double)z[1] - z[2]) - bx * ((double)z[0] - z[2])) * m);
	g.ux = (float)((ay * ((double)u[1] - u[2]) - by * ((double)u[0] - u[2])) * f);
	g.uy = (float)((ax * ((double)u[1] - u[2]) - bx * ((double)u[0] - u[2])) * m);
	g.vx = (float)((ay * ((double)w[1] - w[2]) - by * ((double)w[0] - w[2])) * f);
	g.vy = (float)((ax * ((double)w[1] - w[2]) - bx * ((double)w[0] - w[2])) * m);
	return true;
}

void Raster::edge(Edge &e, const ScreenVertex &a, const ScreenVertex &b, const Gradients &g) {
	e.iy = a.iy;
	e.rows = b.iy - a.iy;
	const float py = (float)((double)e.iy - a.y), dy = (float)((double)b.y - a.y);
	const double dx = (double)b.x - a.x;
	e.x = (float)(dx * py / dy + a.x);
	e.dx = (float)((float)dx / (double)dy);
	const float px = (float)((double)e.x - a.x);
	e.z = (float)((double)g.zx * px + (double)g.zy * py + a.rhw * -1.0);
	e.dz = (float)((double)e.dx * g.zx + g.zy);
	e.u = (float)((double)g.ux * px + (double)g.uy * py + (double)a.u * a.rhw * -1.0);
	e.du = (float)((double)g.ux * e.dx + g.uy);
	e.v = (float)((double)g.vx * px + (double)g.vy * py + (double)a.v * a.rhw * -1.0);
	e.dv = (float)((double)e.dx * g.vx + g.vy);
}

template<bool transparent>
void Raster::fill(const Edge *left, int lefts, const Edge *right, int rights, int y, const Gradients &g, const RasterTexture &tex) {
	static const uint32 fractions[16] = {
		0, 0x3f800000, 0x3f000000, 0x3eaaaaaa, 0x3e800000, 0x3e4ccccd, 0x3e2aaaad, 0x3e124922,
		0x3e000000, 0x3de38e37, 0x3dcccccd, 0x3dba2e8d, 0x3daaaaa6, 0x3d9d89dc, 0x3d924928, 0x3d88888d
	};
	const float zx16 = mul(g.zx, 16), ux16 = mul(g.ux, 16), vx16 = mul(g.vx, 16);
	float xl = left->x, xr = right->x, z0 = left->z, u0 = left->u, v0 = left->v;
	int rowsl = left->rows, rowsr = right->rows;
	uint16 *line = _buffer + y * _pitch;
	for (;; y++) {
		const int x = firstPixel(xl), n = firstPixel(xr) - x;
		if (n > 0 && y >= 0 && y < _rows && x >= 0 && x + n <= _pitch) {
			const float pre = sub((float)x, xl);
			float oz = add(mul(pre, g.zx), z0), uz = add(mul(pre, g.ux), u0), vz = add(mul(pre, g.vx), v0);
			float z = inverse(oz);
			int segments = n >> 4, rest = n & 15;
			if (!rest) {
				rest = 16;
				segments--;
			}
			float u = mul(uz, z), v = mul(vz, z);
			uint16 *d = line + x;
			for (;;) {
				int du, dv, count;
				float nu, nv;
				const bool last = segments-- <= 0;
				if (!last) {
					oz = add(oz, zx16);
					uz = add(uz, ux16);
					vz = add(vz, vx16);
					z = inverse(oz);
					nu = mul(uz, z);
					nv = mul(vz, z);
					du = (int)mul(sub(nu, u), 4096);
					dv = (int)mul(sub(nv, v), 4096);
					count = 16;
				} else if (rest == 1) {
					const byte c = texel(tex.pixels + (int)u + (int)v * tex.w);
					if (!transparent || c)
						*d = tex.palette[c];
					break;
				} else {
					const float steps = (float)(rest - 1);
					float fraction;
					memcpy(&fraction, &fractions[rest - 1], 4);
					oz = add(oz, mul(steps, g.zx));
					uz = add(uz, mul(steps, g.ux));
					vz = add(vz, mul(steps, g.vx));
					z = inverse(oz);
					nu = mul(uz, z);
					nv = mul(vz, z);
					du = (int)mul(mul(sub(nu, u), fraction), 65536);
					dv = (int)mul(mul(sub(nv, v), fraction), 65536);
					count = rest;
				}
				const int iu = (int)mul(u, 65536), iv = (int)mul(v, 65536);
				const byte *s = tex.pixels + (iu >> 16) + (iv >> 16) * tex.w;
				const int step = (du >> 16) + (dv >> 16) * tex.w;
				uint32 fu = (uint32)iu << 16, fv = (uint32)iv << 16;
				const uint32 fdu = (uint32)du << 16, fdv = (uint32)dv << 16;
				for (int i = 0; i < count; i++) {
					const byte c = texel(s);
					if (!transparent || c)
						*d = tex.palette[c];
					d++;
					s += step;
					fv += fdv;
					if (fv < fdv)
						s += tex.w;
					fu += fdu;
					if (fu < fdu)
						s++;
				}
				if (last)
					break;
				u = nu;
				v = nv;
			}
		}
		line += _pitch;
		if (--rowsr <= 0) {
			if (--rights <= 0)
				return;
			right++;
			xr = right->x;
			rowsr = right->rows;
		} else {
			xr = add(xr, right->dx);
		}
		if (--rowsl <= 0) {
			if (--lefts <= 0)
				return;
			left++;
			xl = left->x;
			z0 = left->z;
			u0 = left->u;
			v0 = left->v;
			rowsl = left->rows;
		} else {
			xl = add(xl, left->dx);
			z0 = add(z0, left->dz);
			u0 = add(u0, left->du);
			v0 = add(v0, left->dv);
		}
	}
}

void Raster::polygon(ScreenVertex *v, int count, const RasterTexture &tex) {
	if (tex.skip)
		return;
	const float su = (float)tex.w - 2.0f, sv = (float)tex.h - 2.0f;
	int top = 0, bottom = 0;
	for (int i = 0; i < count; i++) {
		v[i].x -= 0.5f;
		v[i].y -= 0.5f;
		v[i].iy = (int32)ceil(v[i].y);
		v[i].u = (float)((double)v[i].u * su + 1.0);
		v[i].v = (float)((double)v[i].v * sv + 1.0);
		if ((uint32)v[i].iy < (uint32)v[top].iy)
			top = i;
		if ((uint32)v[i].iy > (uint32)v[bottom].iy)
			bottom = i;
	}
	const int first = v[top].iy, last = v[bottom].iy;
	if (first == last)
		return;
	while (v[(top + 1) % count].iy == first)
		top = (top + 1) % count;
	while (v[(bottom + 1) % count].iy == last)
		bottom = (bottom + 1) % count;
	Gradients g;
	if (!gradients(v, count, g))
		return;
	Edge left[kMaxEdges], right[kMaxEdges];
	int lefts = 0, rights = 0;
	for (int i = top; v[i].iy != last && rights < kMaxEdges;) {
		const int n = (i + 1) % count;
		if (v[n].iy != v[i].iy)
			edge(right[rights++], v[i], v[n], g);
		i = n;
	}
	for (int i = bottom; v[i].iy != first && lefts < kMaxEdges;) {
		const int n = (i + 1) % count;
		if (v[n].iy != v[i].iy)
			edge(left[kMaxEdges - ++lefts], v[n], v[i], g);
		i = n;
	}
	if (tex.transparent)
		fill<true>(left + kMaxEdges - lefts, lefts, right, rights, first, g, tex);
	else
		fill<false>(left + kMaxEdges - lefts, lefts, right, rights, first, g, tex);
}

} // End of namespace Overseer
} // End of namespace TexMurphy
