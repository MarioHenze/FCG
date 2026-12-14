
//////
//
// Includes
//

// C++ STL
#include <stdexcept> // std::logic_error in the generated handout's TODO stubs
#include <vector>

// Implemented header
#include "topology.h"



//////
//
// Function implementations
//

auto labelShells (fcg::Mesh &mesh, OpenMesh::VPropHandleT<ShellId> shellIds) -> ShellCounts
{
	//## stub: shell labelling by region growing
	//## gap:
	//  Partition the vertices into shells (connected components) by region growing:
	//
	//  - Visit the vertices with `mesh.vertices()`. Every vertex that still has no shell, i.e. whose
	//    `mesh.property(shellIds, vertex)` is `unassignedShell`, starts a new shell with the next free ID (0, 1, 2, ...).
	//  - Grow the new shell from that seed vertex until it cannot grow any further: give its ID to every unlabelled
	//    neighbour of every vertex in the shell. The outgoing halfedges of a vertex, `vertex.outgoing_halfedges()`,
	//    lead to all of its neighbours: a halfedge `h` points to `h.to()`.
	//  - Keep the vertices whose neighbours you still have to visit on an explicit stack, e.g. a
	//    `std::vector<OpenMesh::SmartVertexHandle>`, instead of using recursion. A recursive implementation runs out of
	//    call stack on large meshes like dragon.obj (437k vertices) and crashes.
	//  - Label a vertex as soon as you put it on the stack, so that no vertex ends up on the stack more than once.
	//
	//  While growing a shell, also find out whether it is closed:
	//  - It is open as soon as one of its halfedges lies on a boundary, i.e. has no face: `h.is_boundary()`. Ask
	//    yourself why it suffices to check the outgoing halfedges of the vertices you visit.
	//  - An isolated vertex has no halfedges at all. It is a shell, but not a closed surface.
	//
	//  Return the number of shells (beta0) and the number of closed shells (beta2).
	//## solution
	// Region growing, also known as flood fill, partitions the vertices into connected components: start at any vertex
	// that has no shell yet, give it a new shell ID, and keep spreading that ID to every neighbour that does not have
	// one yet, until the region stops growing. The region is then one complete shell, because every vertex connected to
	// the seed by a path of edges was reached along that path. The next unlabelled vertex starts the next shell. Every
	// vertex gets labelled exactly once, and every edge is looked at twice, once from each end, so the whole labelling
	// takes time proportional to V + E.
	ShellCounts counts;

	// The vertices whose neighbours still have to be visited. We use an explicit stack instead of recursion: a
	// recursive flood fill nests one function call per vertex along a long path through the mesh, and on a mesh with
	// hundreds of thousands of vertices, this exhausts the call stack (typically just 1 to 8 MiB) and crashes the
	// program. A std::vector grows on the heap instead. We reuse it for all shells, which saves reallocations.
	//
	// Popping the most recent vertex makes this a depth-first traversal. Taking vertices from the front of a queue
	// instead would make it breadth-first. Both reach exactly the same vertices, only in a different order, so for
	// labelling shells the choice doesn't matter.
	std::vector<OpenMesh::SmartVertexHandle> stack;
	for (const auto seed : mesh.vertices())
	{
		// A vertex reached while growing an earlier shell already belongs to that complete shell
		if (mesh.property(shellIds, seed) != unassignedShell)
			continue;

		// Start a new shell. Handing out IDs consecutively from 0 means they cover exactly the range [0, beta0) once we
		// are done, which is what the applet relies on to choose shell colors and fill its shell legend.
		const auto shell = static_cast<ShellId>(counts.shells++);

		// Whether the shell has any halfedges, and whether any of them lies on a boundary; see below for why we need
		// both to decide whether the shell is closed.
		bool hasHalfedges = false, hasBoundary = false;

		// Label vertices when they are pushed, not when they are popped. A vertex usually has several neighbours in
		// the shell, and each of them would push it again if we only labelled it once popped. Labelling on push keeps
		// every vertex on the stack at most once.
		mesh.property(shellIds, seed) = shell;
		stack.push_back(seed);
		while (!stack.empty())
		{
			const auto vertex = stack.back();
			stack.pop_back();

			// The outgoing halfedges of a vertex lead to all of its neighbours: each halfedge points from `vertex` to
			// its `to()` vertex. Circulating around a vertex like this is exactly what the halfedge data structure is
			// made for. It takes constant time per neighbour, without searching any list of faces or edges.
			for (const auto halfedge : vertex.outgoing_halfedges())
			{
				// A halfedge without a face runs along a boundary, i.e. the rim of a hole in the surface. Looking only at
				// outgoing halfedges is enough to find every boundary halfedge of the shell: each halfedge is the
				// outgoing halfedge of the vertex it starts from, and that vertex belongs to this very shell, so we
				// visit it before the shell is complete.
				hasHalfedges = true;
				if (halfedge.is_boundary())
					hasBoundary = true;

				// Spread the shell to the neighbour unless it is already labelled. An already labelled neighbour can
				// only belong to this same shell, since a neighbour of a vertex in a complete earlier shell would have
				// been included in that shell.
				const auto neighbour = halfedge.to();
				if (mesh.property(shellIds, neighbour) == unassignedShell) {
					mesh.property(shellIds, neighbour) = shell;
					stack.push_back(neighbour);
				}
			}
		}

		// The shell is complete. It contributes to beta2 if it is a closed surface, which requires two things:
		// - It has no boundary halfedge.
		// - It has halfedges at all. An isolated vertex has no halfedges, and hence no boundary either, but it is a
		//   single point, not a surface, so it does not contribute to beta2.
		//
		// Why does a closed shell contribute exactly 1 to beta2? Informally, beta2 counts the closed surfaces, i.e. the
		// independent "enclosures", of a shape. Formally, it is the rank of its second homology group, and every
		// closed, connected and *orientable* surface has exactly one generator there: the surface itself. OpenMesh can
		// only represent orientable surfaces, because the two halfedges along an edge always run in opposite
		// directions, which forces the two adjacent faces to be oriented consistently. A closed non-orientable surface
		// like the Klein bottle, which would have beta2 = 0, can therefore never occur here.
		//
		// What about non-manifold vertices, where several fans of faces meet like in a bow tie? Such fans are
		// connected through their shared vertex, so they rightly form a single shell. OpenMesh can only store such a
		// vertex if its fans have boundary, so the shell is never counted as closed, and topologically, it isn't.
		if (hasHalfedges && !hasBoundary)
			++counts.closedShells;
	}
	return counts;
	//## end
}

auto firstBettiNumber (const ShellCounts &shells, const ElementCounts &counts) -> std::int64_t
{
	//## stub: first Betti number from the Euler-Poincare formula
	//## gap:
	//  The Euler characteristic chi of a polygon mesh can be computed in two ways: from its numbers of vertices, edges
	//  and faces, and from its Betti numbers. The Euler-Poincare formula states that both agree:
	//
	//      V - E + F  =  chi  =  beta0 - beta1 + beta2
	//
	//  Solve for beta1. Careful: the counts are unsigned (`std::size_t`), but V - E is negative for almost every mesh.
	//  Convert them to `std::int64_t` before computing anything.
	//## solution
	// The Euler characteristic chi of a cell complex can be computed in two very different ways: by counting its cells,
	// and from its Betti numbers. The Euler-Poincare formula states that both agree:
	//
	//     V - E + F  =  chi  =  beta0 - beta1 + beta2
	//
	// A polygon mesh is such a cell complex: its vertices are the 0-cells, its edges the 1-cells, and its faces the
	// 2-cells. The latter requires every face to be a disk, i.e. a polygon without holes, which holds for every face
	// OpenMesh can store. Isolated vertices fit in seamlessly: each adds 1 to V and is a shell of its own, so it also
	// adds 1 to beta0.
	//
	// Region growing gave us beta0 (the number of shells) and beta2 (the number of closed shells) directly. beta1, the
	// number of independent loops on the surface that cannot be contracted to a point, follows by rearranging:
	//
	//     beta1 = beta0 + beta2 - (V - E + F)
	//
	// The counts arrive as std::size_t, which is unsigned. But V - E is negative for virtually every mesh: a closed
	// triangle mesh has about E = 3V edges, for example. Unsigned arithmetic cannot represent negative values. They
	// wrap around to huge positive numbers instead. Because the wrap-around is modular, the final result would happen
	// to come out right once converted to a signed type, but every negative intermediate value would be wrong, e.g. if
	// we compared it, printed it or converted it to floating point. Converting to a signed 64-bit type up front makes
	// every intermediate value mean what it says. For the same reason, the result is signed: if the inputs are
	// inconsistent, beta1 can come out negative, and the applet reports that instead of hiding it.
	//
	// The counts must only include live elements. OpenMesh merely marks deleted elements until the next garbage
	// collection, so e.g. mesh.n_vertices() can be larger than the number of vertices that actually exist. The applet
	// passes the live counts it collects after loading.
	const auto V = static_cast<std::int64_t>(counts.vertices);
	const auto E = static_cast<std::int64_t>(counts.edges);
	const auto F = static_cast<std::int64_t>(counts.faces);
	const auto beta0 = static_cast<std::int64_t>(shells.shells);
	const auto beta2 = static_cast<std::int64_t>(shells.closedShells);
	const std::int64_t eulerCharacteristic = V - E + F;
	return beta0 + beta2 - eulerCharacteristic;

	// To interpret the result, look at the shells one at a time (all Betti numbers, like V - E + F, add up over the
	// shells):
	// - A closed surface of genus g, i.e. a sphere with g handles attached, has beta1 = 2g: every handle contributes
	//   two independent loops, one around it and one through it. A sphere has beta1 = 0, a torus beta1 = 2.
	// - A surface of genus g with b > 0 boundary loops has beta1 = 2g + b - 1. A disk has beta1 = 0, an annulus (a
	//   tube) beta1 = 1.
	// - An isolated vertex has beta1 = 0.
	// So if every shell is closed, beta1 is even, and beta1 / 2 is the total genus of all shells.
	//## end
}
