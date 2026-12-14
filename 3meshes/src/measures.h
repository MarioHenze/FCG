
#ifndef __3MESHES_MEASURES_H__
#define __3MESHES_MEASURES_H__


//////
//
// Includes
//

// FCG Framework
#include <FCG/Mesh/mesh.h>



//////
//
// Functions
//

/// \brief
/// 	Computes the total surface area of a triangle mesh.
///
/// The surface of a triangle mesh is made of flat triangles, so its area is the sum of the areas of its triangles.
/// Orientation does not matter: a triangle has the same area whichever way it faces.
///
/// \pre
/// 	Every live face of \p mesh is a triangle. The applet triangulates every mesh right after loading (see
/// 	\ref prepareMesh), so this always holds for the meshes it passes in.
///
/// \param mesh
/// 	The mesh to measure.
///
/// \return
/// 	The total area, in squared units of the mesh's coordinates.
[[nodiscard]] auto surfaceArea (const fcg::Mesh &mesh) -> double;

/// \brief
/// 	Computes the signed volume enclosed by a closed triangle mesh.
///
/// The volume is positive if the faces are oriented outward, i.e. if their vertices run counter-clockwise when seen
/// from outside the solid, and negative if they are all oriented inward. For a mesh made of several closed shells,
/// the result is the sum of the shells' signed volumes. A cavity whose faces point into the cavity therefore
/// subtracts its volume from the solid around it, just as it should.
///
/// \pre
/// 	Every live face of \p mesh is a triangle.
///
/// \note
/// 	The result is only meaningful if the mesh is closed, i.e. has no boundary. For an open mesh, the returned
/// 	value depends on arbitrary implementation details and must not be relied upon.
///
/// \param mesh
/// 	The mesh to measure.
///
/// \return
/// 	The signed volume, in cubed units of the mesh's coordinates.
[[nodiscard]] auto enclosedVolume (const fcg::Mesh &mesh) -> double;


#endif // __3MESHES_MEASURES_H__
