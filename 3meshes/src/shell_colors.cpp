
//////
//
// Includes
//

// C++ STL
#include <algorithm>
#include <cmath>

// Implemented header
#include "shell_colors.h"



//////
//
// Module-private symbols
//

// Anonymous namespace begin
namespace {

/// \brief Converts a color from HSV to RGB.
///
/// \param hue The hue as a fraction of a full turn around the color circle, in [0, 1).
/// \param saturation The saturation, in [0, 1].
/// \param value The value, i.e. the brightness, in [0, 1].
///
/// \return The RGB color, in the same encoding the HSV components refer to.
[[nodiscard]] auto hsvToRgb (float hue, float saturation, float value) -> glm::vec3
{
	// Locate the hue on the six segments of the color circle, between two neighbouring primaries/secondaries
	const float sector = hue * 6.f;
	const int index = static_cast<int>(sector) % 6;
	const float within = sector - std::floor(sector);
	const float p = value * (1.f - saturation);
	const float q = value * (1.f - saturation * within);
	const float t = value * (1.f - saturation * (1.f - within));

	// Build the RGB color from the segment's three corners, in the order of the segment's index
	switch (index)
	{
		case 0: return {value, t, p};
		case 1: return {q, value, p};
		case 2: return {p, value, t};
		case 3: return {p, q, value};
		case 4: return {t, p, value};
		default: return {value, p, q};
	}
}

/// \brief Decodes one sRGB-encoded color channel to linear light.
///
/// \param code The encoded channel value, in [0, 1].
///
/// \return The linear channel value, in [0, 1].
[[nodiscard]] auto decodeSrgb (float code) -> float {
	return code <= .04045f  ?  code/12.92f : std::pow((code + .055f)/1.055f, 2.4f);
}

// Anonymous namespace end
}



//////
//
// Function implementations
//

auto shellDisplayColor (ShellId shell) -> glm::vec3
{
	// Unlabelled vertices stay a neutral grey, so that gaps in a labelling stand out among the saturated shell colors
	if (shell < 0)
		return glm::vec3(.4f);

	// Advancing the hue by the golden ratio's fractional part per shell spreads consecutive IDs evenly over the color
	// circle without ever repeating a hue exactly. With many shells, hues necessarily get close; alternating the
	// saturation and brightness in a different rhythm keeps such neighbours apart.
	constexpr float goldenRatioFraction = .61803398875f;
	const float hue = std::fmod(.58f + goldenRatioFraction * static_cast<float>(shell), 1.f);
	const float saturation = shell % 2 ? .5f : .8f;
	const float value = (shell / 2) % 2 ? .75f : .95f;
	return hsvToRgb(hue, saturation, value);
}

auto shellColor (ShellId shell) -> fcg::Mesh::Color {
	// The display color is sRGB-encoded like any color picked on screen, while the renderer works in linear light and
	// encodes its output for display itself
	const auto display = shellDisplayColor(shell);
	return {decodeSrgb(display.r), decodeSrgb(display.g), decodeSrgb(display.b), 1.f};
}

auto makeShellColoredMesh (const fcg::Mesh &mesh, OpenMesh::VPropHandleT<ShellId> shellIds) -> fcg::Mesh
{
	// Copying a mesh copies all of its properties, including the shell IDs, under the same property handle
	fcg::Mesh colored = mesh;

	// The GPU upload prefers corner colors over vertex colors, so any corner colors of the source must go. OpenMesh
	// reference-counts requests for standard properties, so release until they are really gone. Face colors rank below
	// vertex colors and need no attention.
	while (colored.has_halfedge_colors())
		colored.release_halfedge_colors();
	if (!colored.has_vertex_colors())
		colored.request_vertex_colors();

	// Give every vertex its shell's color, and mark the color as present, as the framework's mesh type requires
	for (const auto vertex : colored.vertices()) {
		colored.set_color(vertex, shellColor(colored.property(shellIds, vertex)));
		colored.data(vertex).hasColor = true;
	}
	return colored;
}

auto summarizeShells (const fcg::Mesh &mesh, OpenMesh::VPropHandleT<ShellId> shellIds, std::size_t shellCount)
	-> ShellSummary
{
	// Never trust the reported count with an allocation: a correct one cannot exceed the number of vertices
	std::size_t vertexCount = 0;
	for ([[maybe_unused]] const auto vertex : mesh.vertices())
		++vertexCount;
	ShellSummary summary;
	summary.shells.resize(std::min(shellCount, vertexCount));
	const auto collected = [&summary] (ShellId shell) {
		return shell >= 0 && static_cast<std::size_t>(shell) < summary.shells.size();
	};

	// Count the vertices of every shell, and those without a valid label
	for (const auto vertex : mesh.vertices()) {
		const ShellId shell = mesh.property(shellIds, vertex);
		if (collected(shell))
			++summary.shells[shell].vertices;
		else if (shell == unassignedShell)
			++summary.unassignedVertices;
		else
			++summary.invalidVertices;
	}

	// Count the faces of every shell by their first corner; in a correct labelling, all corners agree anyway
	for (const auto face : mesh.faces()) {
		const ShellId shell = mesh.property(shellIds, face.halfedge().to());
		if (collected(shell))
			++summary.shells[shell].faces;
	}

	// The two ends of an edge are connected, so they must carry the same label
	for (const auto edge : mesh.edges()) {
		const auto halfedge = edge.halfedge();
		if (mesh.property(shellIds, halfedge.from()) != mesh.property(shellIds, halfedge.to()))
			++summary.crossingEdges;
	}

	// Every valid ID should name a shell with at least one vertex
	summary.unusedShells = shellCount - summary.shells.size();
	for (const auto &shell : summary.shells)
		if (!shell.vertices)
			++summary.unusedShells;

	// Done!
	return summary;
}
