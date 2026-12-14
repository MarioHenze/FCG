
//////
//
// Includes
//

// C++ STL
#include <vector>

// FCG Framework
#include <FCG/Mesh/mesh_processing.h>

// Implemented header
#include "mesh_preparation.h"



//////
//
// Function implementations
//

auto prepareMesh (fcg::Mesh &mesh) -> std::expected<PreparationReport, std::string>
{
	PreparationReport report;

	// Count before triangulating: triangulation copies the status of a polygon, including the loader's repair marker,
	// to every triangle cut from it
	for (const auto face : mesh.faces()) {
		if (mesh.status(face).fixed_nonmanifold())
			++report.detachedFaces;
		if (mesh.valence(face) > 3)
			++report.triangulatedPolygons;
	}

	// Ear cutting also handles non-convex polygons correctly, but cannot make progress on degenerate ones, e.g. with
	// collinear or repeated corners. Those have no well-defined area anyway, so a simple fan is good enough for them.
	const auto triangulate = [] (fcg::MeshFaceView face) -> std::expected<std::vector<fcg::MeshTriangle>, fcg::MeshError>
	{
		if (auto triangles = fcg::triangulateEarCut(face))
			return triangles;
		return fcg::triangulateFan(face);
	};
	if (auto triangulated = fcg::triangulateMesh(mesh, triangulate); !triangulated)
		return std::unexpected("Cannot triangulate the mesh: " + triangulated.error().message);

	// Report the vertices that will be most interesting when looking at the shells
	for (const auto vertex : mesh.vertices()) {
		if (mesh.is_isolated(vertex))
			++report.isolatedVertices;
		else if (!mesh.is_manifold(vertex))
			++report.bowtieVertices;
	}
	return report;
}
