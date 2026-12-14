
#ifndef __3MESHES_TOPOLOGY_H__
#define __3MESHES_TOPOLOGY_H__


//////
//
// Includes
//

// C++ STL
#include <cstddef>
#include <cstdint>

// FCG Framework
#include <FCG/Mesh/mesh.h>



//////
//
// Types and constants
//

/// \brief Identifies a shell, i.e. a connected component of a mesh.
///
/// Shells are numbered consecutively, starting from 0, so a mesh with \c n shells uses exactly the IDs 0 to \c n-1.
using ShellId = int;

/// The shell ID of a vertex that has not been assigned to any shell yet.
inline constexpr ShellId unassignedShell = -1;



//////
//
// Structs and enums
//

/// The shell statistics of a mesh, which directly yield two of its three Betti numbers.
struct ShellCounts
{
	/// \brief The number of shells, i.e. connected components.
	///
	/// This is the Betti number <tt>beta0</tt>. An isolated vertex is an open shell of its own.
	std::size_t shells = 0;

	/// \brief The number of closed shells, i.e. connected components that are closed surfaces without boundary.
	///
	/// This is the Betti number <tt>beta2</tt>. In 3D, all closed shells are orientable, so it is sufficient to exclude
	/// shells from the count that have at least one boundary edge or that consist of an isolated vertex.
	std::size_t closedShells = 0;
};

/// The numbers of live mesh elements; elements marked as deleted are not counted.
struct ElementCounts
{
	/// The number of vertices V, including isolated ones.
	std::size_t vertices = 0;

	/// The number of edges E.
	std::size_t edges = 0;

	/// The number of faces F.
	std::size_t faces = 0;
};



//////
//
// Functions
//

/// \brief Determines the shells of a mesh by region growing, labelling every vertex with the ID of its shell.
///
/// Two vertices belong to the same shell if a path of edges connects them. The shells are numbered consecutively from
/// 0 in the order they are discovered. Each closed shell, i.e. each shell that has at least one face and no boundary,
/// is counted additionally.
///
/// \pre The property \p shellIds holds \ref unassignedShell for every live vertex of \p mesh.
///
/// \param mesh
/// 	The mesh to analyze. Only the values of the \p shellIds property change; its geometry and connectivity stay the
/// 	same.
/// \param shellIds A vertex property of \p mesh that receives the shell ID of every live vertex.
///
/// \return
/// 	The number of shells, i.e. the Betti number beta0, and the number of closed shells, i.e. the Betti number beta2.
[[nodiscard]] auto labelShells (fcg::Mesh &mesh, OpenMesh::VPropHandleT<ShellId> shellIds) -> ShellCounts;

/// \brief Computes the first Betti number beta1 of a mesh from its other two Betti numbers and its element counts.
///
/// Uses the Euler-Poincare formula, which links the Euler characteristic of a polygon mesh, computed from its element
/// counts, to its Betti numbers.
///
/// \param shells The Betti numbers beta0 and beta2 of the mesh, as found by \ref labelShells.
/// \param counts The numbers of live vertices, edges and faces of the mesh.
///
/// \return
/// 	The first Betti number beta1. It is signed, so that inconsistent inputs can surface as a negative value instead
/// 	of wrapping around to a huge positive number.
[[nodiscard]] auto firstBettiNumber (const ShellCounts &shells, const ElementCounts &counts) -> std::int64_t;


#endif // __3MESHES_TOPOLOGY_H__
