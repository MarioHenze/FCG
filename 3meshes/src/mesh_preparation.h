
#ifndef __3MESHES_MESH_PREPARATION_H__
#define __3MESHES_MESH_PREPARATION_H__


//////
//
// Includes
//

// C++ STL
#include <cstddef>
#include <expected>
#include <string>

// FCG Framework
#include <FCG/Mesh/mesh.h>



//////
//
// Structs and enums
//

/// What \ref prepareMesh changed about a mesh, and which topological peculiarities it found.
struct PreparationReport
{
	/// \brief
	/// 	The number of faces the mesh loader could not connect to their neighbours.
	///
	/// OpenMesh refuses faces that would create connectivity it cannot represent, e.g. a third face along an edge.
	/// When loading with \c fcg::MeshTopologyPolicy::Repair, such a face is inserted with its own copies of its
	/// vertices instead, which makes it a separate shell with boundary.
	std::size_t detachedFaces = 0;

	/// The number of polygons with more than three corners that were split into triangles.
	std::size_t triangulatedPolygons = 0;

	/// \brief
	/// 	The number of non-manifold "bow-tie" vertices, where several separate fans of faces meet.
	///
	/// Topologically, the fans are connected through the vertex, so they belong to the same shell. OpenMesh can only
	/// store such a vertex if each fan has a boundary.
	std::size_t bowtieVertices = 0;

	/// The number of isolated vertices, which have no edges; each of them is a shell of its own.
	std::size_t isolatedVertices = 0;
};



//////
//
// Functions
//

/// \brief
/// 	Prepares a freshly loaded mesh for analysis: splits all polygons into triangles, and reports its topological
/// 	peculiarities.
///
/// Triangulation keeps every vertex and adds one edge and one face per inserted diagonal, so the Euler characteristic
/// V - E + F, and with it all Betti numbers, stays the same. The area stays the same as long as the polygons are
/// planar. Vertex, face and corner attributes are retained: each triangle inherits the properties of the polygon it
/// was cut from.
///
/// \param mesh
/// 	The mesh to triangulate in place. Its vertex handles stay valid.
///
/// \return
/// 	The report, or a message describing why a polygon could not be triangulated. On failure, polygons processed up to
/// 	that point remain triangulated.
[[nodiscard]] auto prepareMesh (fcg::Mesh &mesh) -> std::expected<PreparationReport, std::string>;


#endif // __3MESHES_MESH_PREPARATION_H__
