
#ifndef __3MESHES_TEST_SHAPES_H__
#define __3MESHES_TEST_SHAPES_H__


//////
//
// Includes
//

// C++ STL
#include <cstddef>
#include <optional>
#include <span>
#include <string>

// FCG Framework
#include <FCG/Mesh/mesh.h>



//////
//
// Structs and enums
//

/// The exact results of the exercise's computations for a test shape.
struct ExpectedResults
{
	/// The surface area.
	double area = 0;

	/// The signed enclosed volume, or \c std::nullopt for shapes with boundary, whose volume is undefined.
	std::optional<double> volume;

	/// The Betti number beta0, i.e. the number of shells.
	std::size_t beta0 = 0;

	/// The Betti number beta1, i.e. the number of independent cutting cycles that don't separate the surface.
	std::size_t beta1 = 0;

	/// The Betti number beta2, i.e. the number of closed shells.
	std::size_t beta2 = 0;
};

/// A procedurally generated mesh whose area, volume and Betti numbers are known exactly.
struct TestShape
{
	/// The short name of the shape.
	std::string name;

	/// A one-sentence description of the shape and what makes it interesting.
	std::string description;

	/// The generated quad mesh; it still has to go through \ref prepareMesh like any loaded mesh.
	fcg::Mesh mesh;

	/// What the exercise's computations should yield for the shape.
	ExpectedResults expected;
};



//////
//
// Functions
//

/// \brief Lists the names of all available test shapes.
///
/// The test shapes are built from unit cubes ("voxels") on an integer grid, so their areas and volumes are exact
/// integers, and their surfaces can have any number of handles, holes and shells.
///
/// \return The names, in the order expected by \ref makeTestShape. The strings are static.
[[nodiscard]] auto testShapeNames () -> std::span<const char *const>;

/// \brief The index of the gallery, which combines most other test shapes in a single scene.
///
/// \return A valid index for \ref makeTestShape.
[[nodiscard]] auto galleryTestShape () -> std::size_t;

/// \brief Generates a test shape.
///
/// \param index The index of the shape in \ref testShapeNames.
///
/// \return The shape together with its expected results.
///
/// \throws std::out_of_range If \p index does not name a test shape.
/// \throws std::runtime_error If OpenMesh refuses a face, which would be a bug in the shape's definition.
[[nodiscard]] auto makeTestShape (std::size_t index) -> TestShape;


#endif // __3MESHES_TEST_SHAPES_H__
