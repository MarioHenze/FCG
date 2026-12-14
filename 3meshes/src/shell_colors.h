
#ifndef __3MESHES_SHELL_COLORS_H__
#define __3MESHES_SHELL_COLORS_H__


//////
//
// Includes
//

// C++ STL
#include <cstddef>
#include <vector>

// GLM library
#include <glm/vec3.hpp>

// FCG Framework
#include <FCG/Mesh/mesh.h>

// Local includes
#include "topology.h"



//////
//
// Structs and enums
//

/// The size of one shell.
struct ShellInfo {
	/// The number of vertices labelled with the shell's ID.
	std::size_t vertices = 0;

	/// The number of faces whose first corner is labelled with the shell's ID.
	std::size_t faces = 0;
};

/// \brief
/// 	The shells found by \ref labelShells as seen from their labels, together with any inconsistencies among those
/// 	labels.
///
/// A correct labelling has none of the inconsistencies counted here. Note that a labelling with no inconsistencies can
/// still be wrong: e.g., giving every vertex the same ID passes all checks, but is only correct for a connected mesh.
struct ShellSummary
{
	/// The size of each shell, indexed by shell ID.
	std::vector<ShellInfo> shells;

	/// The number of vertices still labelled \ref unassignedShell.
	std::size_t unassignedVertices = 0;

	/// The number of vertices labelled with an ID that is neither \ref unassignedShell nor a valid shell ID.
	std::size_t invalidVertices = 0;

	/// The number of edges whose two vertices have different labels, although connected vertices share their shell.
	std::size_t crossingEdges = 0;

	/// The number of valid shell IDs that no vertex is labelled with.
	std::size_t unusedShells = 0;
};



//////
//
// Functions
//

/// \brief Chooses the display color of a shell.
///
/// Consecutive IDs step through the hue circle by the golden angle, which keeps neighbouring IDs far apart in hue and
/// never repeats a hue exactly, and additionally alternate between two saturations and two brightnesses.
/// \ref unassignedShell and other negative IDs are grey.
///
/// \param shell The shell ID.
///
/// \return The sRGB-encoded color, suitable for the GUI.
[[nodiscard]] auto shellDisplayColor (ShellId shell) -> glm::vec3;

/// \brief Chooses the rendering color of a shell.
///
/// \param shell The shell ID.
///
/// \return The color of \ref shellDisplayColor as an opaque linear RGBA value, which is what the mesh renderer expects.
[[nodiscard]] auto shellColor (ShellId shell) -> fcg::Mesh::Color;

/// \brief Creates a copy of a mesh in which every vertex has the color of its shell.
///
/// Since all vertices of a face belong to the same shell, every face appears in a single shell color.
///
/// \param mesh The labelled mesh.
/// \param shellIds The vertex property holding the shell IDs.
///
/// \return
/// 	The colored copy. Any other colors of the source are removed, so that they cannot take precedence when uploading
/// 	the copy to the GPU.
[[nodiscard]] auto makeShellColoredMesh (const fcg::Mesh &mesh, OpenMesh::VPropHandleT<ShellId> shellIds) -> fcg::Mesh;

/// \brief Collects the shells of a labelled mesh and checks the labels for consistency.
///
/// \param mesh The labelled mesh.
/// \param shellIds The vertex property holding the shell IDs.
/// \param shellCount
/// 	The number of shells the labelling reported. IDs from 0 to <tt>shellCount-1</tt> are valid. A correct count
/// 	never exceeds the number of live vertices. If it does, only that many shells are collected, and higher labels
/// 	count as invalid.
///
/// \return The shells and the inconsistencies found.
[[nodiscard]] auto summarizeShells (
	const fcg::Mesh &mesh, OpenMesh::VPropHandleT<ShellId> shellIds, std::size_t shellCount
) -> ShellSummary;


#endif // __3MESHES_SHELL_COLORS_H__
