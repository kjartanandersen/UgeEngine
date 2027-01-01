/**
 * @file MeshGeometry.h
 * @brief Changes a mesh's vertices and indices while a model is imported.
 * @ingroup group_renderer
 */

#pragma once

#include "Uge/Renderer/Mesh.h"

#include <cstdint>
#include <vector>

#include <glm/glm.hpp>


/**
 * @brief Works on vertices and triangle indices before they are uploaded. Needs no GL context.
 * @ingroup group_renderer
 */
namespace Uge::MeshGeometry
{

	/**
	 * @brief Transforms the positions and normals.
	 * @param vertices The vertices. A normal that can't be normalized becomes +Z.
	 * @param indices Triangle indices into @p vertices.
	 * @param transform The transform.
	 * @ingroup group_renderer
	 *
	 * A mirroring transform turns every triangle's front to its back, so the winding is
	 * reversed for one.
	 */
	void Transform(std::vector<MeshVertex>& vertices, std::vector<uint32_t>& indices,
		const glm::mat4& transform);

	/**
	 * @brief Replaces the normals with ones calculated from the triangles.
	 * @param vertices The vertices. One whose triangles need different normals is split.
	 * @param indices Triangle indices into @p vertices, counterclockwise from the front.
	 * @param smoothingAngle The largest angle between two triangles that are shaded as one
	 *        smooth surface, in degrees. `0` gives flat shading.
	 * @ingroup group_renderer
	 *
	 * Triangles meet where their positions are equal, whether or not they share the vertex,
	 * so a texture seam doesn't show as an edge.
	 */
	void GenerateNormals(std::vector<MeshVertex>& vertices, std::vector<uint32_t>& indices,
		float smoothingAngle);

}
