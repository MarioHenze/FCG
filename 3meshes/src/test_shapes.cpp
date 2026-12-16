
//////
//
// Includes
//

// C++ STL
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

// GLM library
#include <glm/vec3.hpp>

// Implemented header
#include "test_shapes.h"



//////
//
// Module-private symbols
//

// Anonymous namespace begin
namespace {

/// Bit flags selecting the sides of a voxel, by the direction their outward normal points in.
enum Side : unsigned {
	NegX = 1u << 0, PosX = 1u << 1,
	NegY = 1u << 2, PosY = 1u << 3,
	NegZ = 1u << 4, PosZ = 1u << 5
};

/// A solid made of unit cubes, whose surface becomes one part of a test shape.
struct VoxelSolid
{
	/// The occupied cells; cell (x, y, z) is the unit cube from (x, y, z) to (x+1, y+1, z+1).
	std::vector<glm::ivec3> voxels;

	/// The sides whose faces to leave out wherever they occur on the surface, making the surface open.
	unsigned droppedSides = 0;

	/// Whether to orient the surface inward instead of outward.
	bool inverted = false;
};

/// \brief Assembles meshes from voxel surfaces and isolated points on the integer lattice.
///
/// Vertices are shared by lattice position across everything added to the same builder, so surfaces that touch at a
/// lattice point become connected there.
class LatticeMeshBuilder
{
public:

	////
	// Methods

	/// \brief
	/// 	Adds the boundary surface of a voxel solid, as one quad per side of a voxel that does not touch another
	/// 	voxel.
	///
	/// \param solid The solid.
	/// \param offset The translation applied to all of its voxels.
	///
	/// \throws std::runtime_error If OpenMesh refuses a face, e.g. because the surface is non-manifold.
	void addSurface (const VoxelSolid &solid, const glm::ivec3 &offset)
	{
		// Build a set of all occupied cells for fast neighbour queries
		const std::set<std::array<int, 3>> occupied = [&solid] {
			std::set<std::array<int, 3>> cells;
			for (const auto &voxel : solid.voxels)
				cells.insert({voxel.x, voxel.y, voxel.z});
			return cells;
		}();

		// For each voxel, add a quad for each side that does not touch another voxel and is not dropped
		for (const auto &voxel : solid.voxels)
			for (int axis=0; axis<3; ++axis)
				for (int sign : {-1, 1})
				{
					// Only sides between the solid and empty space are part of its surface
					auto neighbour = voxel;
					neighbour[axis] += sign;
					if (occupied.contains({neighbour.x, neighbour.y, neighbour.z}))
						continue;
					if (solid.droppedSides & (1u << (2*axis + (sign > 0))))
						continue;

					// Span the side with the two other axes. Since u x v = axis for the cyclic successors u and v, the
					// corners base, base+u, base+u+v, base+v run counter-clockwise when seen from the positive axis
					// direction.
					const int u = (axis + 1) % 3, v = (axis + 2) % 3;
					auto base = voxel + offset;
					if (sign > 0)
						base[axis] += 1;
					auto stepU = glm::ivec3(0), stepV = glm::ivec3(0);
					stepU[u] = 1;
					stepV[v] = 1;
					std::array corners{vertex(base), vertex(base + stepU), vertex(base + stepU + stepV), vertex(base + stepV)};

					// Reverse the order where the outward direction is the negative axis, and once more if inverted
					if ((sign < 0) != solid.inverted)
						std::reverse(corners.begin(), corners.end());
					if (!mesh.add_face(corners[0], corners[1], corners[2], corners[3]).is_valid())
						throw std::runtime_error("OpenMesh refused a face of a test shape");
				}
	}

	/// \brief
	/// 	Adds a vertex that belongs to no face.
	///
	/// \param point
	/// 	The lattice position of the vertex.
	void addIsolatedVertex (const glm::ivec3 &point) {
		static_cast<void>(vertex(point));
	}

	/// \brief
	/// 	Releases the assembled mesh.
	///
	/// \return
	/// 	The mesh. The builder is left empty.
	[[nodiscard]] auto release () -> fcg::Mesh {
		lattice.clear();
		return std::move(mesh);
	}


private:

	////
	// Methods

	/// \brief
	/// 	Finds or creates the vertex at a lattice position.
	///
	/// \param point
	/// 	The lattice position.
	///
	/// \return
	/// 	The handle of the vertex.
	[[nodiscard]] auto vertex (const glm::ivec3 &point) -> fcg::Mesh::VertexHandle
	{
		const std::array key{point.x, point.y, point.z};
		if (const auto found = lattice.find(key); found != lattice.end())
			return found->second;
		const auto created = mesh.add_vertex(fcg::Mesh::Point(
			static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)
		));
		lattice.emplace(key, created);
		return created;
	}


	////
	// Fields

	/// The mesh being assembled.
	fcg::Mesh mesh;

	/// The vertex at each occupied lattice position.
	std::map<std::array<int, 3>, fcg::Mesh::VertexHandle> lattice;
};

/// \brief
/// 	Fills a box of cells.
///
/// \param size
/// 	The number of cells along each axis.
///
/// \return
/// 	All cells from (0, 0, 0) to <tt>size - 1</tt>.
[[nodiscard]] auto box (const glm::ivec3 &size) -> std::vector<glm::ivec3>
{
	std::vector<glm::ivec3> cells;
	for (int z = 0; z < size.z; ++z)
		for (int y = 0; y < size.y; ++y)
			for (int x = 0; x < size.x; ++x)
				cells.emplace_back(x, y, z);
	return cells;
}

/// \brief Removes cells from a set of cells.
///
/// \param cells The cells to remove from.
/// \param removed The cells to remove.
///
/// \return The remaining cells.
[[nodiscard]] auto without (std::vector<glm::ivec3> cells, std::initializer_list<glm::ivec3> removed)
	-> std::vector<glm::ivec3>
{
	std::erase_if(cells, [&removed] (const glm::ivec3 &cell) {
		return std::find(removed.begin(), removed.end(), cell) != removed.end();
	});
	return cells;
}

/// One test shape: how to build it, and what it should yield.
struct ShapeDefinition
{
	/// The short name.
	const char *name;

	/// The one-sentence description.
	const char *description;

	/// The expected results.
	ExpectedResults expected;

	/// Adds the shape to a builder at the given offset.
	void (*build) (LatticeMeshBuilder &builder, const glm::ivec3 &offset);
};

/// The unit cube.
const VoxelSolid cube{.voxels = {{0, 0, 0}}};

/// The unit cube, inside out.
const VoxelSolid invertedCube{.voxels = {{0, 0, 0}}, .inverted = true};

/// A square ring of 8 cells around a hole along the Y axis, which makes its surface a torus.
const VoxelSolid torus{.voxels = without(box({3, 1, 3}), {{1, 0, 1}})};

/// A slab of 5 by 3 cells with two holes along the Y axis, which makes its surface a double torus.
const VoxelSolid doubleTorus{.voxels = without(box({5, 1, 3}), {{1, 0, 1}, {3, 0, 1}})};

/// A block of 3 by 3 by 3 cells with an enclosed cavity in its center.
const VoxelSolid hollowCube{.voxels = without(box({3, 3, 3}), {{1, 1, 1}})};

/// The unit cube without its top face.
const VoxelSolid openBox{.voxels = {{0, 0, 0}}, .droppedSides = PosY};

/// The unit cube without its bottom face.
const VoxelSolid upturnedBox{.voxels = {{0, 0, 0}}, .droppedSides = NegY};

/// The unit cube without its top and bottom faces.
const VoxelSolid tube{.voxels = {{0, 0, 0}}, .droppedSides = NegY | PosY};

/// \brief Adds two open boxes whose rims touch at a single vertex.
///
/// The lower box opens upward and the upper box downward, so that their rims meet at lattice point (1, 1, 1) relative
/// to the offset. Both fans of faces around that vertex have a boundary, which is what allows OpenMesh to store it. The
/// upper box is the one further back along the Z axis, so that it doesn't hide the shared vertex in the initial view.
///
/// \param builder The builder to add the boxes to.
/// \param offset The translation applied to both boxes.
void addBowTie (LatticeMeshBuilder &builder, const glm::ivec3 &offset) {
	builder.addSurface(openBox, offset + glm::ivec3{0, 0, 1});
	builder.addSurface(upturnedBox, offset + glm::ivec3{1, 1, 0});
}

/// The shapes, in the order of the GUI. Lengths and areas are in lattice units.
const std::array shapes{
	ShapeDefinition {
		"Cube", "A unit cube: a closed surface of genus 0, like a sphere.",
		{.area = 6, .volume = 1, .beta0 = 1, .beta1 = 0, .beta2 = 1},
		[] (LatticeMeshBuilder &builder, const glm::ivec3 &offset) { builder.addSurface(cube, offset); }
	},
	ShapeDefinition {
		"Inverted cube", "The unit cube with all faces turned inside out, so its volume is negative.",
		{.area = 6, .volume = -1, .beta0 = 1, .beta1 = 0, .beta2 = 1},
		[] (LatticeMeshBuilder &builder, const glm::ivec3 &offset) { builder.addSurface(invertedCube, offset); }
	},
	ShapeDefinition {
		"Torus (genus 1)", "A square ring of 8 unit cubes: a closed surface of genus 1, topologically a torus.",
		{.area = 32, .volume = 8, .beta0 = 1, .beta1 = 2, .beta2 = 1},
		[] (LatticeMeshBuilder &builder, const glm::ivec3 &offset) { builder.addSurface(torus, offset); }
	},
	ShapeDefinition {
		"Double torus (genus 2)",
		"A slab of 5x3 unit cubes with two holes: a closed surface of genus 2, topologically a double torus.",
		{.area = 50, .volume = 13, .beta0 = 1, .beta1 = 4, .beta2 = 1},
		[] (LatticeMeshBuilder &builder, const glm::ivec3 &offset) { builder.addSurface(doubleTorus, offset); }
	},
	ShapeDefinition {
		"Hollow cube",
		"A 3x3x3 block with a cubic cavity: two closed shells, the inner one facing into the cavity, which therefore "
		"subtracts its volume.",
		{.area = 60, .volume = 26, .beta0 = 2, .beta1 = 0, .beta2 = 2},
		[] (LatticeMeshBuilder &builder, const glm::ivec3 &offset) { builder.addSurface(hollowCube, offset); }
	},
	ShapeDefinition {
		"Open box", "A unit cube without its top face: a disk, with boundary and hence without a volume.",
		{.area = 5, .volume = std::nullopt, .beta0 = 1, .beta1 = 0, .beta2 = 0},
		[] (LatticeMeshBuilder &builder, const glm::ivec3 &offset) { builder.addSurface(openBox, offset); }
	},
	ShapeDefinition {
		"Tube / annulus", "A unit cube without its top and bottom faces: an annulus, which has one loop around it.",
		{.area = 4, .volume = std::nullopt, .beta0 = 1, .beta1 = 1, .beta2 = 0},
		[] (LatticeMeshBuilder &builder, const glm::ivec3 &offset) { builder.addSurface(tube, offset); }
	},
	ShapeDefinition {
		"Bow-tie",
		"Two open boxes touching at a single corner of their rims: a non-manifold vertex, through which they form one "
		"connected shell.",
		{.area = 10, .volume = std::nullopt, .beta0 = 1, .beta1 = 0, .beta2 = 0},
		&addBowTie
	},
	ShapeDefinition {
		"Gallery", "All shapes in two rows, plus an isolated vertex, which is a shell of its own.",
		{.area = 173, .volume = std::nullopt, .beta0 = 10, .beta1 = 7, .beta2 = 6},
		[] (LatticeMeshBuilder &builder, const glm::ivec3 &offset) {
			// Leave gaps of two cells between the shapes, so that no two of them share a lattice point. Shells are
			// numbered in the order their vertices were added (for the reference region growing implementation), so the
			// two rows will read left to right in the same order that the shell legend will read top to bottom.
			// - back row: the large shapes
			builder.addSurface(torus, offset + glm::ivec3{0, 0, 0});
			builder.addSurface(doubleTorus, offset + glm::ivec3{5, 0, 0});
			builder.addSurface(hollowCube, offset + glm::ivec3{12, 0, 0});
			// - front row: the small shapes, with the (invisible) isolated vertex at the very right.
			builder.addSurface(cube, offset + glm::ivec3{0, 0, 5});
			builder.addSurface(invertedCube, offset + glm::ivec3{3, 0, 5});
			builder.addSurface(openBox, offset + glm::ivec3{6, 0, 5});
			builder.addSurface(tube, offset + glm::ivec3{9, 0, 5});
			addBowTie(builder, offset + glm::ivec3{12, 0, 5});
			builder.addIsolatedVertex(offset + glm::ivec3{15, 0, 5});
		}
	}
};

/// The names of all shapes, for the GUI.
const auto names = [] {
	std::array<const char*, shapes.size()> result{};
	for (std::size_t i=0; i<shapes.size(); ++i)
		result[i] = shapes[i].name;
	return result;
}();

// Anonymous namespace end
}



//////
//
// Function implementations
//

auto testShapeNames () -> std::span<const char *const> {
	return names;
}

auto galleryTestShape () -> std::size_t {
	return shapes.size() - 1;
}

auto makeTestShape (std::size_t index) -> TestShape {
	const auto &definition = shapes.at(index);
	LatticeMeshBuilder builder;
	definition.build(builder, glm::ivec3(0));
	return {definition.name, definition.description, builder.release(), definition.expected};
}
