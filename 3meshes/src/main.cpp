
//////
//
// Includes
//

// C++ STL
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

// SDL3 library
#include <SDL3/SDL.h>

// Dear ImGui library
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

// FCG Framework
#include <FCG/run.h>
#include <FCG/player.h>
#include <FCG/applet/orbit_camera.h>
#include <FCG/Extras/file_dialog.h>
#include <FCG/Extras/file_filters.h>
#include <FCG/Extras/gui.h>
#include <FCG/Mesh/mesh_loader.h>
#include <FCG/Mesh/mesh_processing.h>
#include <FCG/Render/gpu_mesh.h>
#include <FCG/Render/line_renderer.h>
#include <FCG/Render/line_set_builder.h>
#include <FCG/Render/mesh_renderer.h>

// Local includes
#include "measures.h"
#include "mesh_preparation.h"
#include "shell_colors.h"
#include "test_shapes.h"
#include "topology.h"



//////
//
// Structs and enums
//

/// A computed quantity together with the time it took to compute it.
struct TimedValue
{
	/// The computed value.
	double value = 0;

	/// The duration of the computation, in milliseconds.
	double milliseconds = 0;
};

/// Everything the Betti number computation found out about the current mesh.
struct TopologyResult
{
	/// The shells as counted by \ref labelShells, i.e. the Betti numbers beta0 and beta2.
	ShellCounts counts;

	/// The duration of \ref labelShells, in milliseconds.
	double labelMilliseconds = 0;

	/// The Betti number beta1 as computed by \ref firstBettiNumber, unless that failed.
	std::optional<std::int64_t> beta1;

	/// Why \ref beta1 is missing, if it is.
	std::string beta1Message;

	/// The shells as seen from the labels, and any inconsistencies among them.
	ShellSummary summary;
};



//////
//
// Classes
//

/// Load meshes or generate test shapes, compute their area, volume and Betti numbers, and display their shells.
class MeshAnalysisApplet : public fcg::Applet
{
public:

	////
	// Interface: fcg::Applet

	/// Return the applet's display name.
	[[nodiscard]] auto name () const -> const std::string& override {
		static const std::string value = "Mesh Analysis";
		return value;
	}

	/// \brief Borrow the camera and start with the test shape gallery.
	///
	/// \param device Unused; loading uses the player's device.
	/// \param player The player supplying the camera and the scene.
	///
	/// \throws std::runtime_error If no camera is active or the gallery cannot be prepared.
	void init (fcg::Device &device, fcg::Player &player) override
	{
		// The orbit camera registered alongside us is the active one; it outlives this applet
		const auto active = player.activeCamera();
		camera = active ? *active : nullptr;
		if (!camera)
			throw std::runtime_error("This exercise requires an active camera");
		player.clearColor() = {.025f, .03f, .045f, 1.f};

		// Look at the scene obliquely from above, which shows the holes of the test shapes; fitting the view to a mesh
		// keeps this orientation
		camera->setOrientation(glm::normalize(glm::vec3(-.15f, -.6f, -.8f)), {0.f, 1.f, 0.f});

		// Start with the scene that shows off the most topology at once
		selectedShape = static_cast<int>(galleryTestShape());
		loadTestShape(player);
		if (!mesh)
			throw std::runtime_error(error);
	}

	/// \brief
	///		Called by the framework when something happened that requires rebuilding pipelines that render to the main
	///		window.
	///
	/// We don't manage any GPU pipelines ourselves, but our renderers do, so we replace them.
	///
	/// \param device Unused; the player supplies the device.
	/// \param player The player supplying the effective scene target.
	void recreatePipelines (fcg::Device &device, fcg::Player &player) override
	{
		// Release old renderers first - they are most likely unusable anyway
		meshRenderer.reset();
		lineRenderer.reset();

		// Replace the mesh renderer
		auto newMeshRenderer = fcg::MeshRenderer::create(
			player, layout(shading), {.cullMode=cullMode(cullBackFaces)}
		);
		if (newMeshRenderer) {
			meshRenderer = std::move(*newMeshRenderer);
			if (gpuMesh)
				meshRenderingError.clear();
		} else
			meshRenderingError = newMeshRenderer.error().message;

		// Replace the boundary line renderer
		auto newLineRenderer = fcg::LineRenderer::create(player, boundaryRendererOptions(boundaryOnTop));
		if (newLineRenderer)
			lineRenderer = std::move(*newLineRenderer);
		else
			reportError(std::format("Cannot draw boundary edges: {}", newLineRenderer.error().message));
	}

	/// \brief Nothing depends on the viewport size; the camera handles its projection.
	///
	/// \param device Unused.
	/// \param oldViewportSize Unused.
	/// \param player Unused.
	void onViewportResize (fcg::Device &device, const glm::uvec2 &oldViewportSize, fcg::Player &player) override {}

	/// The scene is static; computations only run when requested through the GUI.
	void update (fcg::Device&, fcg::Player&, float) override {}

	/// \brief Display the mesh and analysis windows.
	///
	/// \param device Unused; all operations use the player's device.
	/// \param player The player supplying the window, device and camera.
	void gui (fcg::Device &device, fcg::Player &player) override
	{
		displayMeshWindow(player);
		displayAnalysisWindow(player);

		// Fit the view to a new mesh only now that the windows are laid out, so it can avoid them
		if (fitPending) {
			fitPending = false;
			fitView(player);
		}
	}

	/// \brief Draw the mesh in its selected coloring, and optionally its boundary edges on top.
	///
	/// \param device Unused; resources already belong to the player's device.
	/// \param state Current viewing transformations supplied by the active camera.
	/// \param pass Active scene render pass.
	/// \param command Unsubmitted command buffer containing the pass.
	/// \param player Receives redraw requests after rendering errors.
	void render (
		fcg::Device &device, fcg::RenderState &state, SDL_GPURenderPass *pass, SDL_GPUCommandBuffer *command,
		fcg::Player &player
	) override
	{
		const auto viewport = state.viewportSize();
		if (!viewport.x || !viewport.y)
			return;

		// The surface, colored by its shells if requested and available, and by its own colors otherwise
		const bool drawShells = coloring == shellColoring && gpuShellMesh;
		const auto *surface = drawShells ? &*gpuShellMesh : gpuMesh ? &*gpuMesh : nullptr;
		if (showMesh && surface && meshRenderer) {
			fcg::MeshDrawOptions options;
			if (!drawShells && !hasFileColors())
				options.color = {1.f / 32.f, .25f, 2.f / 3.f, 1.f};
			options.lighting.enabled = lighting;
			meshRenderer->draw(*surface, state, command, pass, options);
		}

		// The boundary edges come last, as they are blended over the opaque surface
		if (showBoundary && boundaryEdgeCount && boundaryLines && lineRenderer) {
			if (auto drawn = lineRenderer->draw(*boundaryLines, state, command, pass); !drawn) {
				const auto message = std::format("Cannot draw boundary edges: {}", drawn.error().message);
				if (error != message) {
					reportError(message);
					player.requireSceneRedraw();
				}
			}
		}
	}


private:

	////
	// Constants

	/// The coloring that displays the mesh's own colors, or a uniform color if it has none.
	static constexpr int meshColoring = 0;

	/// The coloring that displays one color per shell.
	static constexpr int shellColoring = 1;

	/// Shading with one normal per triangle, which shows the facets.
	static constexpr int flatShading = 0;

	/// Shading with interpolated vertex normals, which hides the facets.
	static constexpr int smoothShading = 1;

	/// The linear RGBA color of boundary edges.
	static constexpr glm::vec4 boundaryColor{1.f, .05f, .02f, 1.f};

	/// The full width of boundary edges, in framebuffer pixels.
	static constexpr float boundaryWidth = 3.f;

	/// The color of messages from unimplemented exercise tasks.
	static constexpr ImVec4 todoColor{1.f, .8f, .3f, 1.f};

	/// The color of consistency warnings and mismatches.
	static constexpr ImVec4 warningColor{1.f, .45f, .35f, 1.f};

	/// The color of matching results.
	static constexpr ImVec4 okColor{.45f, .9f, .45f, 1.f};


	////
	// Methods: GPU resources

	/// Select the GPU channels: normals only for smooth shading (flat shading uses geometric normals), always colors.
	[[nodiscard]] static auto layout (int shading) -> fcg::GPUMeshLayout {
		return {.normals=shading == smoothShading, .colors=true, .texCoords=false};
	}

	/// Select two-sided rendering or back-face culling.
	[[nodiscard]] static auto cullMode (bool enabled) -> SDL_GPUCullMode {
		return enabled ? SDL_GPU_CULLMODE_BACK : SDL_GPU_CULLMODE_NONE;
	}

	/// \brief Select how boundary edges are composited with the surface.
	///
	/// \param onTop Whether to show boundary edges through the surface instead of only where they are visible.
	///
	/// \return The options for the line renderer. Lines are blended for smooth edges and pass the depth test where
	/// 	they lie exactly on the surface.
	[[nodiscard]] static auto boundaryRendererOptions (bool onTop) -> fcg::RendererOptions {
		return {
			.depthTest=!onTop, .depthWrite=false, .depthCompare=SDL_GPU_COMPAREOP_LESS_OR_EQUAL, .alphaBlending=true
		};
	}

	/// \brief Upload a triangulated mesh for drawing, leaving the source unchanged.
	///
	/// \param device The device receiving the geometry.
	/// \param source The mesh to upload; all of its faces must be triangles.
	/// \param shading Flat shading uses geometric triangle normals; smooth shading regenerates all vertex normals.
	///
	/// \return The uploaded mesh, or the reason why the upload failed.
	[[nodiscard]] static auto uploadMesh (fcg::Device &device, const fcg::Mesh &source, int shading)
		-> std::expected<fcg::GPUMesh, fcg::RenderError>
	{
		const fcg::GPUMeshOptions options{.layout=layout(shading)};
		if (shading != smoothShading)
			return fcg::GPUMesh::create(device, source, options);

		// Regenerate every normal on a temporary copy, so authored normals cannot mix in
		auto smooth = source;
		for (auto vertex : smooth.vertices())
			smooth.data(vertex).hasNormal = false;
		for (auto face : smooth.faces())
			smooth.data(face).hasNormal = false;
		for (auto corner : smooth.halfedges())
			smooth.data(corner).hasNormal = false;
		fcg::MeshPreprocessingPolicy<> policy;
		policy.vertexNormals = fcg::vertexNormalAngleWeights;
		return fcg::GPUMesh::create(device, smooth, policy, options);
	}

	/// \brief Collect the boundary loops of a mesh as closed polylines and upload them.
	///
	/// The boundary halfedges of a mesh form closed loops along their \c next links, one loop per hole, so following
	/// them yields the outlines of all holes.
	///
	/// \param device The device receiving the lines.
	/// \param source The mesh whose boundary to collect.
	/// \param edgeCount Receives the number of boundary edges.
	///
	/// \return The uploaded line set, or the reason why the upload failed.
	[[nodiscard]] static auto uploadBoundary (fcg::Device &device, const fcg::Mesh &source, std::size_t &edgeCount)
		-> std::expected<fcg::LineSet, fcg::RenderError>
	{
		auto builder = fcg::LineSetBuilder::create();
		builder.setConstantColor(boundaryColor);
		builder.setConstantWidth(boundaryWidth);
		edgeCount = 0;
		std::vector<bool> visited(source.n_halfedges(), false);
		std::vector<fcg::LineNode> loop;
		for (const auto start : source.halfedges())
		{
			if (!start.is_boundary() || visited[start.idx()])
				continue;

			// Follow the loop until it closes; the visited check also stops at any corrupt link
			loop.clear();
			auto halfedge = start;
			do {
				visited[halfedge.idx()] = true;
				++edgeCount;
				const auto &point = source.point(halfedge.from());
				loop.emplace_back(glm::vec3(point[0], point[1], point[2]));
				halfedge = halfedge.next();
			} while (halfedge != start && !visited[halfedge.idx()]);
			if (loop.size() >= 3)
				builder.addPolyline(loop, true);
			else if (loop.size() == 2)
				builder.addPolyline(loop, false);
		}
		return builder.upload(device);
	}


	////
	// Methods: scene management

	/// Retain a diagnostic for the panel and forward it to the application's log.
	void reportError (std::string message) {
		error = std::move(message);
		SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "3meshes: %s", error.c_str());
	}

	/// Whether the source mesh has colors of its own, which the default coloring shows.
	[[nodiscard]] auto hasFileColors () const -> bool {
		return metadata.vertices.colors || metadata.faces.colors || metadata.corners.colors;
	}

	/// Load a mesh file, retaining the current scene if loading fails.
	void loadMesh (const std::filesystem::path &path, fcg::Player &player)
	{
		// Let the loader detach faces it cannot connect, instead of failing on the many real-world meshes with flaws
		auto loaded = fcg::MeshLoader::global().load(path, {.topology=fcg::MeshTopologyPolicy::Repair});
		if (!loaded) {
			reportError(std::format("Cannot load '{}': {}", path.string(), loaded.error().message));
			return;
		}
		replaceMesh(std::move(*loaded), path, path.filename().string(), std::nullopt, {}, player);
	}

	/// Generate the selected test shape and make it the current scene.
	void loadTestShape (fcg::Player &player)
	{
		try {
			auto shape = makeTestShape(static_cast<std::size_t>(selectedShape));
			replaceMesh(
				std::move(shape.mesh), {}, std::move(shape.name), shape.expected, std::move(shape.description), player
			);
		}
		catch (const std::exception &failure) {
			reportError(std::format("Cannot generate the test shape: {}", failure.what()));
		}
	}

	/// \brief Prepare a mesh, upload it and fit the view to it, then make it the current scene.
	///
	/// Nothing about the current scene changes unless the new mesh is prepared successfully. All results of earlier
	/// computations are discarded, since they belong to the previous mesh.
	///
	/// \param source The mesh, as loaded or generated.
	/// \param path The file the mesh was loaded from, or empty for a test shape.
	/// \param name The display name of the mesh.
	/// \param nextExpected The exact results for a test shape, or \c std::nullopt for a loaded mesh.
	/// \param description A description of a test shape.
	/// \param player The player supplying the device and camera.
	void replaceMesh (
		fcg::Mesh source, const std::filesystem::path &path, std::string name,
		std::optional<ExpectedResults> nextExpected, std::string description, fcg::Player &player
	)
	{
		// Triangulate, so the exercise tasks only have to deal with triangles, and look for topological peculiarities
		auto nextMesh = std::make_unique<fcg::Mesh>(std::move(source));
		auto nextPreparation = prepareMesh(*nextMesh);
		if (!nextPreparation) {
			reportError(nextPreparation.error());
			return;
		}
		auto nextMetadata = fcg::extra::collectMeshMetadata(*nextMesh);
		if (!nextMetadata.vertexCount || !nextMetadata.bounds) {
			reportError("The selected mesh has no vertices.");
			return;
		}

		// The shell ID of every vertex lives in a custom OpenMesh property, which starts out unassigned
		OpenMesh::VPropHandleT<ShellId> nextShellIds;
		nextMesh->add_property(nextShellIds, "v:shell");
		for (const auto vertex : nextMesh->vertices())
			nextMesh->property(nextShellIds, vertex) = unassignedShell;

		// A drawing failure must not prevent the analysis
		auto &device = player.device();
		std::optional<fcg::GPUMesh> nextSurface;
		std::string nextSurfaceError;
		if (nextMetadata.faceCount) {
			if (auto uploaded = uploadMesh(device, *nextMesh, shading))
				nextSurface = std::move(*uploaded);
			else
				nextSurfaceError = uploaded.error().message;
		} else
			nextSurfaceError = "The selected mesh has no faces to draw.";
		if (nextSurface && !meshRenderer && !meshRenderingError.empty())
			nextSurfaceError = meshRenderingError;
		std::size_t nextBoundaryEdgeCount = 0;
		std::optional<fcg::LineSet> nextBoundary;
		if (auto uploaded = uploadBoundary(device, *nextMesh, nextBoundaryEdgeCount))
			nextBoundary = std::move(*uploaded);
		else
			nextSurfaceError = std::format("Cannot draw boundary edges: {}", uploaded.error().message);

		// Commit all prepared scene state together
		meshFilepath = path;
		sceneName = std::move(name);
		sceneDescription = std::move(description);
		expected = nextExpected;
		mesh = std::move(nextMesh);
		preparation = *nextPreparation;
		metadata = std::move(nextMetadata);
		shellIds = nextShellIds;
		gpuMesh = std::move(nextSurface);
		boundaryLines = std::move(nextBoundary);
		boundaryEdgeCount = nextBoundaryEdgeCount;
		meshRenderingError = std::move(nextSurfaceError);
		error.clear();
		clearResults();
		fitPending = true;
		player.requireSceneRedraw();
	}

	/// Discard the results of all computations, e.g. because they belong to a previous mesh.
	void clearResults ()
	{
		area.reset();
		volume.reset();
		topology.reset();
		areaMessage.clear();
		volumeMessage.clear();
		topologyMessage.clear();
		gpuShellMesh.reset();
		coloring = meshColoring;
	}

	/// Show the registered mesh formats and load the selected file; cancelling keeps the current scene.
	void openMesh (fcg::Player &player)
	{
		// Use the native blocking picker, keeping its result on the application thread
		auto selected = fcg::extra::showOpenFileDialog({
			.parent=player.mainWindow(), .title="Open mesh",
			.filters=fcg::extra::meshFileFilters(fcg::MeshLoader::global().fileFormats())
		});
		if (!selected) {
			reportError(std::format("File dialog failed: {}", selected.error().message));
			return;
		}
		if (!selected->paths.empty() && !selected->paths.front().empty())
			loadMesh(selected->paths.front(), player);
	}

	/// \brief Move the camera back along its viewing direction until the whole mesh fits into the view.
	///
	/// The orientation stays as it is, so the view only jumps as much as needed. The focal point, around which the
	/// camera orbits, ends up at the center of the mesh's bounding box. Horizontally, the mesh is fitted into the gap
	/// our windows leave free in the middle of the viewport, as they would hide it otherwise.
	///
	/// \pre Called during the GUI pass, after the windows have been displayed.
	void fitView (fcg::Player &player)
	{
		if (!metadata.bounds || !camera)
			return;

		// Fit the bounding sphere of the bounding box into the narrower of the two fields of view
		const auto &bounds = *metadata.bounds;
		const glm::dvec3 center = .5 * (bounds.minimum + bounds.maximum);
		const double radius = std::max(.001, 1.1 * glm::length(.5 * (bounds.maximum - bounds.minimum)));
		const auto viewport = player.viewportSize();
		const double aspect = double(std::max(1u, viewport.x)) / double(std::max(1u, viewport.y));
		const auto *perspective = std::get_if<fcg::CameraParameters::Intrinsics::PerspectiveFov>(
			&camera->params().intrinsics.fovY
		);
		const double halfFovY = glm::radians(.5 * (perspective ? perspective->angle : 60.));
		const auto *gui = ImGui::GetMainViewport();
		const float guiCenter = gui->Pos.x + .5f * gui->Size.x, guiHalfWidth = .5f * gui->Size.x;
		float freeHalfWidth = guiHalfWidth;
		if (leftWindowEnd && *leftWindowEnd < guiCenter)
			freeHalfWidth = std::min(freeHalfWidth, guiCenter - *leftWindowEnd);
		if (rightWindowStart && *rightWindowStart > guiCenter)
			freeHalfWidth = std::min(freeHalfWidth, *rightWindowStart - guiCenter);
		const double freeFraction = std::clamp(double(freeHalfWidth / std::max(1.f, guiHalfWidth)), .25, 1.);
		const double halfFovX = std::atan(std::tan(halfFovY) * aspect * freeFraction);
		const double distance = radius / std::sin(std::min(halfFovX, halfFovY));
		try {
			// Moving the eye keeps the focus distance; setting the focus distance afterwards keeps the eye
			const auto direction = glm::dvec3(camera->params().extrinsics.dir);
			camera->setEye(glm::vec3(center - distance * direction));
			camera->setFocalLength(static_cast<float>(distance));
			camera->setNearPlane(static_cast<float>(std::clamp(.01 * radius, .001, 1.)));
			camera->setFarPlane(static_cast<float>(distance + 3. * radius));
			player.requireSceneRedraw();
		}
		catch (const std::invalid_argument &exception) {
			reportError(std::format("Cannot fit the view to the mesh: {}", exception.what()));
		}
	}

	/// Re-upload geometry and recreate the mesh renderer for new shading and culling settings, committing all or nothing.
	void changeRendering (fcg::Player &player, int nextShading, bool nextCull)
	{
		// A shading change requires geometry with the matching normal channel, for both colorings
		std::optional<fcg::GPUMesh> nextSurface, nextShellSurface;
		if (mesh && nextShading != shading) {
			if (gpuMesh) {
				auto uploaded = uploadMesh(player.device(), *mesh, nextShading);
				if (!uploaded) {
					reportError(uploaded.error().message);
					return;
				}
				nextSurface = std::move(*uploaded);
			}
			if (gpuShellMesh) {
				auto uploaded = uploadMesh(player.device(), makeShellColoredMesh(*mesh, shellIds), nextShading);
				if (!uploaded) {
					reportError(uploaded.error().message);
					return;
				}
				nextShellSurface = std::move(*uploaded);
			}
		}

		// Pipeline options and geometry always change together
		auto nextRenderer = fcg::MeshRenderer::create(player, layout(nextShading), {.cullMode=cullMode(nextCull)});
		if (!nextRenderer) {
			reportError(nextRenderer.error().message);
			return;
		}
		if (nextSurface)
			gpuMesh = std::move(*nextSurface);
		if (nextShellSurface)
			gpuShellMesh = std::move(*nextShellSurface);
		meshRenderer = std::move(*nextRenderer);
		shading = nextShading;
		cullBackFaces = nextCull;
		player.requireSceneRedraw();
	}

	/// Recreate the line renderer to show boundary edges through the surface or not.
	void changeBoundaryDepth (fcg::Player &player, bool onTop)
	{
		auto nextRenderer = fcg::LineRenderer::create(player, boundaryRendererOptions(onTop));
		if (!nextRenderer) {
			reportError(std::format("Cannot draw boundary edges: {}", nextRenderer.error().message));
			return;
		}
		lineRenderer = std::move(*nextRenderer);
		boundaryOnTop = onTop;
		player.requireSceneRedraw();
	}


	////
	// Methods: computations

	/// Return the milliseconds elapsed since the given point in time.
	[[nodiscard]] static auto millisecondsSince (std::chrono::steady_clock::time_point start) -> double {
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}

	/// \brief Run and time one of the measure tasks, turning an unimplemented task into a message.
	///
	/// \param compute The task.
	/// \param result Receives the computed value, or is reset if the task failed.
	/// \param message Receives the reason why the task failed, or is cleared.
	void runMeasure (double (*compute) (const fcg::Mesh&), std::optional<TimedValue> &result, std::string &message)
	{
		result.reset();
		message.clear();
		if (!mesh)
			return;
		try {
			const auto start = std::chrono::steady_clock::now();
			const double value = compute(*mesh);
			result = TimedValue{value, millisecondsSince(start)};
		}
		catch (const std::logic_error &todo) {
			message = todo.what();
		}
		catch (const std::exception &failure) {
			message = std::format("Failed: {}", failure.what());
		}
	}

	/// Compute the surface area with the exercise's implementation.
	void computeArea () {
		runMeasure(&surfaceArea, area, areaMessage);
	}

	/// Compute the enclosed volume with the exercise's implementation.
	void computeVolume () {
		runMeasure(&enclosedVolume, volume, volumeMessage);
	}

	/// \brief Compute the Betti numbers with the exercise's implementation, and color the mesh by its shells.
	///
	/// The shell labels are reset before each run, so that the exercise's implementation always starts from the
	/// documented state, and the labels are checked for consistency afterwards.
	void computeTopology (fcg::Player &player)
	{
		topology.reset();
		topologyMessage.clear();
		gpuShellMesh.reset();
		coloring = meshColoring;
		player.requireSceneRedraw();
		if (!mesh)
			return;

		// beta0 and beta2 by region growing, which also labels every vertex with its shell
		for (const auto vertex : mesh->vertices())
			mesh->property(shellIds, vertex) = unassignedShell;
		TopologyResult result;
		try {
			const auto start = std::chrono::steady_clock::now();
			result.counts = labelShells(*mesh, shellIds);
			result.labelMilliseconds = millisecondsSince(start);
		}
		catch (const std::logic_error &todo) {
			topologyMessage = todo.what();
			return;
		}
		catch (const std::exception &failure) {
			topologyMessage = std::format("Failed: {}", failure.what());
			return;
		}
		result.summary = summarizeShells(*mesh, shellIds, result.counts.shells);

		// beta1 by the Euler-Poincare formula, from the live element counts
		try {
			result.beta1 = firstBettiNumber(
				result.counts, {.vertices=metadata.vertexCount, .edges=metadata.edgeCount, .faces=metadata.faceCount}
			);
		}
		catch (const std::logic_error &todo) {
			result.beta1Message = todo.what();
		}
		catch (const std::exception &failure) {
			result.beta1Message = std::format("Failed: {}", failure.what());
		}
		topology = std::move(result);

		// Turn the labels into colors and show them right away
		if (auto uploaded = uploadMesh(player.device(), makeShellColoredMesh(*mesh, shellIds), shading)) {
			gpuShellMesh = std::move(*uploaded);
			coloring = shellColoring;
		} else
			reportError(std::format("Cannot display the shells: {}", uploaded.error().message));
	}


	////
	// Methods: GUI

	/// \brief Seed a window's placement at the left or right edge of the main viewport, retaining saved settings.
	///
	/// The camera's own window starts out collapsed in the top left corner, so a window on the left goes below its
	/// title bar.
	static void placeWindow (fcg::Player &player, const ImVec2 &size, bool right)
	{
		const auto *viewport = ImGui::GetMainViewport();
		const auto scaled = player.toGuiUnits(size);
		const auto padding = ImGui::GetStyle().WindowPadding;
		ImGui::SetNextWindowSize(scaled, ImGuiCond_FirstUseEver);
		const float x = right ? viewport->WorkPos.x + viewport->WorkSize.x - scaled.x - padding.x
		                      : viewport->WorkPos.x + padding.x;
		const float y = right ? viewport->WorkPos.y + padding.y
		                      : viewport->WorkPos.y + 2.f * padding.y + ImGui::GetFrameHeight();
		ImGui::SetNextWindowPos({x, y}, ImGuiCond_FirstUseEver);
	}

	/// Display wrapped text in the given color.
	static void coloredText (const ImVec4 &color, const std::string &text)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, color);
		ImGui::TextWrapped("%s", text.c_str());
		ImGui::PopStyleColor();
	}

	/// Display wrapped text as a list item; unlike this, \c ImGui::BulletText cuts off long text at the window's edge.
	static void wrappedBullet (const std::string &text) {
		ImGui::Bullet();
		ImGui::TextWrapped("%s", text.c_str());
	}

	/// Display the source selection, preparation report and display settings.
	void displayMeshWindow (fcg::Player &player)
	{
		placeWindow(player, {360.f, 560.f}, true);
		rightWindowStart.reset();
		if (ImGui::Begin("Mesh"))
		{
			rightWindowStart = ImGui::GetWindowPos().x;

			// Select another file through the native dialog
			ImGui::SeparatorText("Source");
			auto filename = meshFilepath.empty() ? std::format("Test shape: {}", sceneName) : sceneName;
			const float buttonWidth = ImGui::CalcTextSize("...").x + 2.f * ImGui::GetStyle().FramePadding.x;
			ImGui::SetNextItemWidth(-buttonWidth - ImGui::GetStyle().ItemSpacing.x);
			ImGui::BeginDisabled();
			ImGui::InputText("##meshFilepath", &filename);
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button("...", {buttonWidth, 0.f}))
				openMesh(player);

			// ...or generate a test shape with known results
			const auto names = testShapeNames();
			const char *loadLabel = "Load test shape";
			ImGui::SetNextItemWidth(
				-ImGui::CalcTextSize(loadLabel).x - 2.f * ImGui::GetStyle().FramePadding.x
				- ImGui::GetStyle().ItemSpacing.x
			);
			ImGui::Combo("##testShape", &selectedShape, names.data(), static_cast<int>(names.size()));
			ImGui::SameLine();
			if (ImGui::Button(loadLabel))
				loadTestShape(player);
			if (!sceneDescription.empty())
				ImGui::TextWrapped("%s", sceneDescription.c_str());

			// What preparation did to the mesh, and which peculiarities it found
			if (mesh) {
				ImGui::SeparatorText("Preparation");
				displayPreparation();
			}

			// Display settings
			ImGui::SeparatorText("Display");
			displayRenderingControls(player);

			// The attributes found in the source
			if (mesh && ImGui::CollapsingHeader("Attributes"))
				fcg::extra::displayMeshMetadata(metadata);

			// Problems
			if (!meshRenderingError.empty()) {
				ImGui::Separator();
				coloredText(warningColor, std::format("Mesh rendering unavailable: {}", meshRenderingError));
			}
			if (!error.empty()) {
				ImGui::Separator();
				coloredText(warningColor, error);
			}
		}
		ImGui::End();
	}

	/// Display what mesh preparation changed and found.
	void displayPreparation () const
	{
		const auto &report = preparation;
		if (report.triangulatedPolygons)
			wrappedBullet(std::format("{} polygons were split into triangles.", report.triangulatedPolygons));
		if (report.detachedFaces)
			wrappedBullet(std::format(
				"{} faces could not be connected to their neighbours while loading, and were attached separately.",
				report.detachedFaces
			));
		if (report.bowtieVertices)
			wrappedBullet(std::format("{} bow-tie vertices, where separate fans of faces meet.", report.bowtieVertices));
		if (report.isolatedVertices)
			wrappedBullet(std::format("{} isolated vertices, each a shell of its own.", report.isolatedVertices));
		if (boundaryEdgeCount)
			wrappedBullet(std::format("{} boundary edges.", boundaryEdgeCount));
		else
			wrappedBullet("No boundary edges.");
	}

	/// Display the coloring, shading and overlay controls.
	void displayRenderingControls (fcg::Player &player)
	{
		ImGui::BeginDisabled(!gpuMesh || !meshRenderer);
		if (ImGui::Checkbox("Show mesh", &showMesh))
			player.requireSceneRedraw();
		ImGui::EndDisabled();

		// Shells can only be shown once they are known
		int nextColoring = coloring;
		if (ImGui::Combo("Coloring", &nextColoring, "Mesh colors\0Shells\0")
		    && (nextColoring == meshColoring || gpuShellMesh)) {
			coloring = nextColoring;
			player.requireSceneRedraw();
		}
		if (!gpuShellMesh && ImGui::IsItemHovered())
			ImGui::SetTooltip("Compute the Betti numbers to color the mesh by its shells.");

		// Stage surface settings until their replacement resources are complete
		int nextShading = shading;
		bool nextCull = cullBackFaces;
		ImGui::Combo("Shading", &nextShading, "Flat\0Smooth\0");
		ImGui::Checkbox("Cull back faces", &nextCull);
		if (nextShading != shading || nextCull != cullBackFaces)
			changeRendering(player, nextShading, nextCull);
		if (ImGui::Checkbox("Lighting", &lighting))
			player.requireSceneRedraw();

		// The boundary overlay shows where the holes of open shells are
		ImGui::BeginDisabled(!boundaryEdgeCount || !boundaryLines || !lineRenderer);
		if (ImGui::Checkbox("Show boundary edges", &showBoundary))
			player.requireSceneRedraw();
		ImGui::SameLine();
		if (bool nextOnTop = boundaryOnTop; ImGui::Checkbox("through surface", &nextOnTop))
			changeBoundaryDepth(player, nextOnTop);
		ImGui::EndDisabled();

		ImGui::BeginDisabled(!mesh);
		if (ImGui::Button("Fit view"))
			fitView(player);
		ImGui::EndDisabled();
	}

	/// Display the element counts, the computation buttons and all results.
	void displayAnalysisWindow (fcg::Player &player)
	{
		placeWindow(player, {400.f, 640.f}, false);
		leftWindowEnd.reset();
		if (ImGui::Begin("Analysis"))
		{
			leftWindowEnd = ImGui::GetWindowPos().x + ImGui::GetWindowSize().x;

			if (!mesh) {
				ImGui::TextUnformatted("No mesh loaded");
				ImGui::End();
				return;
			}

			// The live elements after triangulation, which is what all computations work on
			ImGui::SeparatorText("Elements");
			ImGui::Text("Vertices: %zu   Edges: %zu   Triangles: %zu",
				metadata.vertexCount, metadata.edgeCount, metadata.faceCount);

			// Run the exercise tasks on request
			ImGui::SeparatorText("Compute");
			if (ImGui::Button("Area"))
				computeArea();
			ImGui::SameLine();
			if (ImGui::Button("Volume"))
				computeVolume();
			ImGui::SameLine();
			if (ImGui::Button("Betti numbers"))
				computeTopology(player);
			ImGui::SameLine();
			if (ImGui::Button("All")) {
				computeArea();
				computeVolume();
				computeTopology(player);
			}

			ImGui::SeparatorText("Measures");
			displayMeasures();
			ImGui::SeparatorText("Topology");
			displayTopology();
		}
		ImGui::End();
	}

	/// \brief Start a result table, with a column for expected results if the scene is a test shape.
	///
	/// \param id The ImGui ID of the table.
	///
	/// \return Whether the table is visible; only then must it be ended with \c ImGui::EndTable.
	[[nodiscard]] auto beginResultTable (const char *id) const -> bool
	{
		const int columns = expected ? 3 : 2;
		if (!ImGui::BeginTable(id, columns, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg))
			return false;
		ImGui::TableSetupColumn("Quantity");
		ImGui::TableSetupColumn("Result");
		if (expected)
			ImGui::TableSetupColumn("Expected");
		ImGui::TableHeadersRow();
		return true;
	}

	/// \brief Add one row to a result table.
	///
	/// \param label The name of the quantity.
	/// \param result The computed value, or a placeholder.
	/// \param expectedValue The exact value, if known.
	/// \param matches Whether the computed value matches the exact one, if both are known.
	void resultRow (
		const char *label, const std::string &result, const std::optional<std::string> &expectedValue,
		std::optional<bool> matches
	) const
	{
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(label);
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(result.c_str());
		if (expected) {
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(expectedValue.value_or("-").c_str());
			if (matches) {
				ImGui::SameLine();
				ImGui::TextColored(*matches ? okColor : warningColor, "%s", *matches ? "OK" : "MISMATCH");
			}
		}
	}

	/// Whether a computed measure matches its exact value up to rounding errors.
	[[nodiscard]] static auto matches (double value, double exact) -> bool {
		return std::abs(value - exact) <= 1e-9 * std::max(1., std::abs(exact));
	}

	/// Display the area and volume results.
	void displayMeasures () const
	{
		const auto format = [] (const std::optional<TimedValue> &value) {
			return value ? std::format("{:.10g}", value->value) : std::string("-");
		};
		if (beginResultTable("Measures")) {
			resultRow("Area", format(area),
				expected ? std::optional(std::format("{:.10g}", expected->area)) : std::nullopt,
				area && expected ? std::optional(matches(area->value, expected->area)) : std::nullopt);
			const auto expectedVolume = expected && expected->volume;
			resultRow("Volume", format(volume),
				expected ? std::optional(
					expectedVolume ? std::format("{:.10g}", *expected->volume) : std::string("undefined")
				) : std::nullopt,
				volume && expectedVolume ? std::optional(matches(volume->value, *expected->volume)) : std::nullopt);
			ImGui::EndTable();
		}

		// Unimplemented tasks and failures
		if (!areaMessage.empty())
			coloredText(todoColor, std::format("Area: {}", areaMessage));
		if (!volumeMessage.empty())
			coloredText(todoColor, std::format("Volume: {}", volumeMessage));

		// Help interpreting the volume
		if (volume) {
			if (boundaryEdgeCount)
				coloredText(warningColor, "The mesh has boundary edges, so its volume is undefined.");
			else if (volume->value < 0)
				ImGui::TextWrapped("The volume is negative: the faces are oriented inward.");
		}

		// Timings
		if (area || volume) {
			ImGui::TextDisabled("Time: area %s, volume %s",
				area ? std::format("{:.3f} ms", area->milliseconds).c_str() : "-",
				volume ? std::format("{:.3f} ms", volume->milliseconds).c_str() : "-");
		}
	}

	/// Display the Betti numbers, consistency warnings and shell legend.
	void displayTopology () const
	{
		if (!topologyMessage.empty()) {
			coloredText(todoColor, std::format("Betti numbers: {}", topologyMessage));
			return;
		}
		if (!topology) {
			ImGui::TextDisabled("Not computed yet.");
			return;
		}

		// The three Betti numbers
		const auto &counts = topology->counts;
		const auto expectedCount = [this] (std::size_t ExpectedResults::*member) -> std::optional<std::string> {
			return expected ? std::optional(std::format("{}", (*expected).*member)) : std::nullopt;
		};
		const auto countMatches = [this] (std::int64_t value, std::size_t ExpectedResults::*member) {
			return expected ? std::optional(value == static_cast<std::int64_t>((*expected).*member)) : std::nullopt;
		};
		if (beginResultTable("Betti numbers")) {
			resultRow("beta0 (shells)", std::format("{}", counts.shells), expectedCount(&ExpectedResults::beta0),
				countMatches(static_cast<std::int64_t>(counts.shells), &ExpectedResults::beta0));
			resultRow("beta1", topology->beta1 ? std::format("{}", *topology->beta1) : std::string("-"),
				expectedCount(&ExpectedResults::beta1),
				topology->beta1 ? countMatches(*topology->beta1, &ExpectedResults::beta1) : std::nullopt);
			resultRow("beta2 (closed shells)", std::format("{}", counts.closedShells),
				expectedCount(&ExpectedResults::beta2),
				countMatches(static_cast<std::int64_t>(counts.closedShells), &ExpectedResults::beta2));
			ImGui::EndTable();
		}
		if (!topology->beta1Message.empty())
			coloredText(todoColor, std::format("beta1: {}", topology->beta1Message));

		// Interpretation: with only closed shells, beta1 counts two loops per handle
		const auto beta1 = topology->beta1;
		const bool allClosed = counts.shells == counts.closedShells;
		if (allClosed && beta1 && *beta1 >= 0 && *beta1 % 2 == 0) {
			const auto genus = static_cast<long long>(*beta1 / 2);
			if (counts.shells == 1)
				ImGui::TextWrapped("The shell is closed. Its genus is %lld.", genus);
			else
				ImGui::TextWrapped("All shells are closed. Their total genus is %lld.", genus);
		}
		else if (counts.closedShells <= counts.shells)
			ImGui::TextWrapped("%zu of the %zu shells are closed.", counts.closedShells, counts.shells);
		ImGui::TextDisabled("Time: shell labelling %.3f ms", topology->labelMilliseconds);

		// Anything that cannot be right
		displayConsistencyWarnings();

		// One row per shell, with its color in the 3D view
		if (ImGui::CollapsingHeader("Shells", ImGuiTreeNodeFlags_DefaultOpen))
			displayShellLegend();
	}

	/// Display everything about the shell labels and counts that cannot be right.
	void displayConsistencyWarnings () const
	{
		const auto &counts = topology->counts;
		const auto &summary = topology->summary;
		if (counts.shells > metadata.vertexCount)
			coloredText(warningColor, "There are more shells than vertices.");
		if (counts.closedShells > counts.shells)
			coloredText(warningColor, "There are more closed shells than shells.");
		if (summary.unassignedVertices)
			coloredText(warningColor, std::format(
				"{} vertices have no shell ID; they are drawn grey.", summary.unassignedVertices
			));
		if (summary.invalidVertices)
			coloredText(warningColor, std::format(
				"{} vertices carry a shell ID outside [0, beta0).", summary.invalidVertices
			));
		if (summary.crossingEdges)
			coloredText(warningColor, std::format(
				"{} edges connect vertices with different shell IDs, but connected vertices belong to the same shell.",
				summary.crossingEdges
			));
		if (summary.unusedShells)
			coloredText(warningColor, std::format(
				"{} shell IDs in [0, beta0) are not used by any vertex.", summary.unusedShells
			));
		if (const auto beta1 = topology->beta1) {
			if (*beta1 < 0)
				coloredText(warningColor, "beta1 is negative, which is impossible.");
			else if (counts.shells == counts.closedShells && *beta1 % 2)
				coloredText(warningColor,
					"beta1 is odd, although all shells are closed. Closed orientable surfaces always have an even "
					"beta1.");
		}
	}

	/// Display a scrollable table of all shells with their colors and sizes.
	void displayShellLegend () const
	{
		const auto &shells = topology->summary.shells;
		if (shells.empty()) {
			ImGui::TextDisabled("No shells.");
			return;
		}
		const float rowHeight = ImGui::GetFrameHeightWithSpacing();
		const float height = rowHeight * static_cast<float>(std::min<std::size_t>(shells.size(), 12) + 1);
		constexpr auto flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp
		                     | ImGuiTableFlags_BordersInnerV;
		if (!ImGui::BeginTable("Shell legend", 4, flags, {0.f, height}))
			return;
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Color", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("Shell");
		ImGui::TableSetupColumn("Vertices");
		ImGui::TableSetupColumn("Faces");
		ImGui::TableHeadersRow();

		// Only lay out the visible rows, so that meshes with thousands of shells stay responsive
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(shells.size()));
		while (clipper.Step())
			for (int shell = clipper.DisplayStart; shell < clipper.DisplayEnd; ++shell)
			{
				const auto color = shellDisplayColor(shell);
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::PushID(shell);
				ImGui::ColorButton("##color", {color.r, color.g, color.b, 1.f}, ImGuiColorEditFlags_NoTooltip);
				ImGui::PopID();
				ImGui::TableNextColumn();
				ImGui::Text("%d", shell);
				ImGui::TableNextColumn();
				ImGui::Text("%zu", shells[shell].vertices);
				ImGui::TableNextColumn();
				ImGui::Text("%zu", shells[shell].faces);
			}
		ImGui::EndTable();
	}


	////
	// Fields

	/// The active camera, borrowed from the player; registration order makes it outlive this applet.
	fcg::Camera *camera = nullptr;

	/// The file the current mesh was loaded from, or empty for a test shape.
	std::filesystem::path meshFilepath;

	/// The display name of the current mesh.
	std::string sceneName;

	/// The description of the current test shape, or empty for a loaded mesh.
	std::string sceneDescription;

	/// The exact results for the current test shape, or \c std::nullopt for a loaded mesh.
	std::optional<ExpectedResults> expected;

	/// The index of the test shape selected in the GUI.
	int selectedShape = 0;

	/// The current mesh, triangulated, which all computations work on.
	std::unique_ptr<fcg::Mesh> mesh;

	/// What preparation changed about the current mesh, and what it found.
	PreparationReport preparation;

	/// Element counts, bounds and attributes of the current mesh, collected after preparation.
	fcg::extra::MeshMetadata metadata;

	/// The vertex property of the current mesh that holds the shell IDs.
	OpenMesh::VPropHandleT<ShellId> shellIds;

	/// The surface area, once computed.
	std::optional<TimedValue> area;

	/// Why the surface area is missing, if it is.
	std::string areaMessage;

	/// The enclosed volume, once computed.
	std::optional<TimedValue> volume;

	/// Why the enclosed volume is missing, if it is.
	std::string volumeMessage;

	/// The Betti numbers and shells, once computed.
	std::optional<TopologyResult> topology;

	/// Why the Betti numbers are missing, if they are.
	std::string topologyMessage;

	/// The current mesh with its own colors, uploaded for drawing.
	std::optional<fcg::GPUMesh> gpuMesh;

	/// The current mesh with its shell colors, once the shells are known.
	std::optional<fcg::GPUMesh> gpuShellMesh;

	/// The mesh renderer we use.
	std::optional<fcg::MeshRenderer> meshRenderer;

	/// The boundary loops of the current mesh, uploaded for drawing.
	std::optional<fcg::LineSet> boundaryLines;

	/// The number of boundary edges of the current mesh.
	std::size_t boundaryEdgeCount = 0;

	/// The line renderer used for boundary edges.
	std::optional<fcg::LineRenderer> lineRenderer;

	/// Whether to draw the surface.
	bool showMesh = true;

	/// The selected coloring: \ref meshColoring or \ref shellColoring.
	int coloring = meshColoring;

	/// The selected shading: \ref flatShading or \ref smoothShading.
	int shading = flatShading;

	/// Whether to cull back-facing triangles; false enables two-sided lighting.
	bool cullBackFaces = false;

	/// Whether to apply the renderer's eye-space directional lighting.
	bool lighting = true;

	/// Whether to draw the boundary edges.
	bool showBoundary = true;

	/// Whether to draw the boundary edges through the surface.
	bool boundaryOnTop = false;

	/// Why the mesh cannot be drawn, if it can't; the analysis remains usable.
	std::string meshRenderingError;

	/// Whether the view still has to be fitted to a new mesh, which happens during the next GUI pass.
	bool fitPending = false;

	/// The right edge of the analysis window in ImGui coordinates, unless it is collapsed.
	std::optional<float> leftWindowEnd;

	/// The left edge of the mesh window in ImGui coordinates, unless it is collapsed.
	std::optional<float> rightWindowStart;

	/// The most recent operation failure, displayed until a subsequent operation succeeds.
	std::string error;
};



//////
//
// Function implementations
//

/// Run the mesh analysis applet with the framework's orbit camera.
auto main () -> int {
	return fcg::run<fcg::applet::OrbitCamera, MeshAnalysisApplet>(
		{.mainWindowTitle="FCG Exercise - Mesh Analysis"}
	);
}
