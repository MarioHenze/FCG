
//////
//
// Includes
//

// C++ STL
#include <stdexcept> // std::logic_error in the generated handout's TODO stubs

// Implemented header
#include "measures.h"



//////
//
// Function implementations
//

auto surfaceArea (const fcg::Mesh &mesh) -> double
{
	//## stub: surface area
	//## gap:
	//  Add up the areas of all triangles of the mesh.
	//
	//  - `mesh.faces()` visits every live face. You can get at the three corners of a face in two ways:
	//    - `face.vertices()` visits the vertices of `face` in order, or
	//    - starting from one of the face's halfedges `h = face.halfedge()`, the corners are `h.from()`, `h.to()` and
	//      `h.next().to()`.
	//    `mesh.point(vertex)` returns the position of a vertex as an `OpenMesh::Vec3f`.
	//  - The area of a triangle with corners a, b and c is half the length of the cross product of two of its edge
	//    vectors: 1/2 * |(b-a) x (c-a)|. For OpenMesh vectors, `OpenMesh::cross(u, v)` (or `u % v`) computes the
	//    cross product and `.norm()` the length.
	//  - Large meshes have about a million triangles. Accumulate in double precision, and convert the positions to
	//    `OpenMesh::Vec3d` with `OpenMesh::vector_cast<OpenMesh::Vec3d>(...)` before computing with them.
	//## solution
	// The surface of a triangle mesh consists of flat triangles, so its area is just the sum of their areas. The applet
	// triangulates every mesh before calling us, so a triangle is the only kind of face we have to handle.
	//
	// We compute and accumulate in double precision. A mesh like dragon.obj has close to a million triangles, each of
	// them tiny compared to the total. Adding a tiny value to a large running sum discards the low-order digits of the
	// tiny value. With the roughly 7 significant decimal digits of a float, these rounding errors pile up to a visible
	// error over a million additions. With the roughly 16 digits of a double, they are negligible.
	const auto position = [&mesh] (OpenMesh::VertexHandle vertex) {
		return OpenMesh::vector_cast<OpenMesh::Vec3d>(mesh.point(vertex));
	};
	double area = 0;
	for (const auto face : mesh.faces())
	{
		// Find the three corners through the halfedge structure. Every face stores one of the halfedges that run around
		// it. That halfedge goes from corner a to corner b, and the next halfedge around the face continues from b to c.
		const auto halfedge = face.halfedge();
		const auto a = position(halfedge.from());
		const auto b = position(halfedge.to());
		const auto c = position(halfedge.next().to());

		// The cross product of two edge vectors u and v is perpendicular to the triangle. Its length |u|*|v|*sin(angle)
		// is the area of the parallelogram the two edges span, and the triangle covers exactly half of that
		// parallelogram. Reversing the winding of the triangle flips the direction of the cross product but not its
		// length, which is why the area does not depend on the orientation of the faces.
		area += .5 * OpenMesh::cross(b - a, c - a).norm();
	}
	return area;
	//## end
}

auto enclosedVolume (const fcg::Mesh &mesh) -> double
{
	//## stub: enclosed volume
	//## gap:
	//  Compute the volume with the divergence theorem: pick a fixed reference point o, connect it to every triangle
	//  (a, b, c) of the mesh to form one tetrahedron per triangle, and add up the *signed* volumes of all these
	//  tetrahedra:
	//
	//      V(o, a, b, c) = 1/6 * (a-o) . ((b-o) x (c-o))
	//
	//  - The corners of the triangles must be taken in the winding order of the face (see the `surfaceArea` hints on
	//    how to get them), because the order determines the sign.
	//  - For OpenMesh vectors, `OpenMesh::dot(u, v)` (or `u | v`) computes the dot product.
	//  - Any reference point works for a closed mesh, but a point near the mesh keeps rounding errors small for meshes
	//    that are far away from the origin. The position of the first vertex is a good choice:
	//    `mesh.point(*mesh.vertices().begin())`. Mind meshes without any vertices.
	//  - Again, compute and accumulate in double precision.
	//## solution
	// Gauss's divergence theorem relates the volume of a solid to an integral over its boundary surface. For a triangle
	// mesh, it takes on a pleasantly intuitive discrete form, which we arrive at as follows.
	//
	// Pick any reference point o, and connect it to every triangle (a, b, c) to form a tetrahedron. Its signed volume
	// is
	//
	//     V(o, a, b, c) = 1/6 * (a-o) . ((b-o) x (c-o)).
	//
	// The scalar triple product of the three edge vectors leaving o is the signed volume of the parallelepiped they
	// span, and a tetrahedron fills exactly one sixth of that parallelepiped. The sign is positive if o lies behind
	// the triangle, i.e. on the side opposite to where its normal (b-a) x (c-a) points, and negative if o lies in
	// front of it.
	//
	// Why do these tetrahedra add up to the enclosed volume? Take any point p and follow the ray from o through p.
	// Each tetrahedron containing p belongs to a triangle that this ray crosses beyond p. With outward-facing
	// triangles, the ray crosses a triangle from behind (positive tetrahedron) whenever it leaves the solid, and from
	// the front (negative tetrahedron) whenever it enters it. If p is inside the solid, the ray must leave the solid
	// exactly once more than it enters it beyond p, so p is covered with a net weight of +1. If p is outside, every
	// entry is matched by an exit, and the weights cancel to 0. Summing up all signed tetrahedra therefore measures
	// every point of the solid exactly once and every point outside not at all.
	//
	// This argument shows two more things:
	// - If all faces point inward, every sign flips and we get the negative volume. Likewise, the inward-facing
	//   surface of a cavity inside a solid subtracts the cavity's volume, which is exactly right.
	// - It relies on the surface being closed, because only then are entries and exits balanced. For an open mesh, the
	//   result changes with the reference point and has no geometric meaning. We don't need to handle that case.
	if (mesh.vertices().begin() == mesh.vertices().end())
		return 0;
	const auto position = [&mesh] (OpenMesh::VertexHandle vertex) {
		return OpenMesh::vector_cast<OpenMesh::Vec3d>(mesh.point(vertex));
	};

	// Mathematically, any reference point gives the same result for a closed mesh, even the origin, which is the most
	// common choice. Numerically, the origin can be a bad choice: for a small mesh far away from the origin, all
	// vectors a-o, b-o and c-o are long and almost parallel, and the triple products become differences of huge,
	// almost equal numbers, which loses most significant digits. A point on the mesh itself keeps these vectors as
	// short as the mesh is large. We simply use the position of the first live vertex.
	const auto o = position(*mesh.vertices().begin());

	// Again, compute and accumulate in double precision; see surfaceArea() for the reason.
	double sixfoldVolume = 0;
	for (const auto face : mesh.faces())
	{
		// The corners in winding order, found through the halfedges around the face like in surfaceArea(). Unlike for
		// the area, the order matters here: it determines which side is the front of the triangle, and thereby the
		// sign of its tetrahedron.
		const auto halfedge = face.halfedge();
		const auto a = position(halfedge.from()) - o;
		const auto b = position(halfedge.to()) - o;
		const auto c = position(halfedge.next().to()) - o;

		// Scalar triple product, i.e. six times the signed volume of the tetrahedron (o, a, b, c). We apply the common
		// factor 1/6 once at the end instead of once per triangle.
		sixfoldVolume += OpenMesh::dot(a, OpenMesh::cross(b, c));
	}
	return sixfoldVolume / 6;
	//## end
}
