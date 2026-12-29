/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LAYERSRENDERERQTITEM_H
#define LAYERSRENDERERQTITEM_H

#include <QOpenGLBuffer>
#include <QOpenGLFunctions_4_5_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <animation/particlecompositor.h>
#include <QImage>
#include <QPointer>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QTimer>
#include <QVector3D>
#include <QVector2D>
#include <QMatrix4x4>
#include <QQuaternion>
#include <QVariantList>
#include <QVariantMap>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>
#include <layers/baselayer.h>
#include <layers/domepointerlayer.h>
#include <animation/maskglsl.h>
#include <layers/imagelayer.h>
#include <utils/domegrid.h>
#include <utils/spheregrid.h>
#include "layerarranger.h"
#include "mpvobject.h"

// 3D view output shared with a LayersMirrorQtItem in another window (the floating window).
// The 3D view's render thread renders the scene once more, at the requested size, into one of
// two textures and fences it; the mirror's render thread waits on the fence and shows the
// latest texture. The OpenGL contexts are shared (Qt::AA_ShareOpenGLContexts), so the texture
// names are valid in both.
struct LayersRendererMirrorLink {
    // Requested size in physical pixels, written by the mirror; 0 = no mirror needs the output.
    std::atomic_int requestedWidth = 0;
    std::atomic_int requestedHeight = 0;

    // Published frame, written by the 3D view's render thread. latest is -1 while there is none.
    std::mutex mutex;
    GLuint textures[2] = {0, 0};
    int width = 0;
    int height = 0;
    int latest = -1;
    GLsync fence = nullptr;
};

class LayersRendererQtOpenGLObject : public QObject, protected QOpenGLFunctions_4_5_Core {
    Q_OBJECT
public:
    LayersRendererQtOpenGLObject(QObject* parent = nullptr);
    ~LayersRendererQtOpenGLObject();

    void setWindow(QQuickWindow* window);

    void initializeGL();
    void updateMeshes(double radius, double fov, double angle);

    void addLayer(std::shared_ptr<BaseLayer> layer);
    void clearLayers();
    const std::vector<std::shared_ptr<BaseLayer>>& getLayers();

    void setCameraParams(const QMatrix4x4& viewMatrix, const QMatrix4x4& projectionMatrix);

    // Projection used when the scene is rendered into the NDI capture target, which has its
    // own aspect ratio (16:9 for the perspective camera, 1:1 for fisheye).
    void setNdiProjectionMatrix(const QMatrix4x4& projectionMatrix);

    // The local view normally reuses the NDI target. An arrangement preview
    // draws separately to the window to keep that target on the live show.
    void setNdiCaptureEnabled(bool enabled);
    void setNdiCaptureSize(int width, int height);

    // Valid only after a frame has been rendered into the capture target.
    unsigned int ndiTextureId() const;
    int ndiWidth() const;
    int ndiHeight() const;

    // Mirror output (see LayersRendererMirrorLink): rendered whenever the size is non-zero,
    // also while this item is hidden, with its own projection for the mirror's aspect ratio.
    void setMirrorLink(std::shared_ptr<LayersRendererMirrorLink> link);
    void setMirrorSize(int width, int height);
    void setMirrorProjectionMatrix(const QMatrix4x4& projectionMatrix);

    // Renders the scene once at the given size into an offscreen target on the next frame (also
    // while this item is hidden) and delivers it with snapshotReady (a null image on failure).
    void requestSnapshot(int width, int height, const QMatrix4x4& projectionMatrix);

    void setRenderAsFisheye(bool value);
    // Sphere view: all content is placed on a unit sphere seen from outside at the given
    // distance (in sphere radii) and turned by the rotation (see the FisheyeProjection shader).
    void setSphereView(bool enabled, const QMatrix4x4& rotation, float distance);

#ifdef CLUX_SUPPORT
    // C-Lux preview overlay (top layer): renders the live light colors as a dome-grid ring
    // with a radial alpha fade from 1.0 at the rim toward 0 at the center.
    void setCluxPreviewVisible(bool visible);
    void setCluxPreviewFrame(const QVariantList& frame);
#endif

    void setMpvObject(MpvObject* mpv);

    // fxSource: layer whose post effects apply (a sublayer uses its parent's), nullptr = layer.
    void renderLayer(const BaseLayer* layer, int eyeMode, float angle, const QMatrix4x4& viewMatrix, const QMatrix4x4& projectionMatrix,
                     const BaseLayer* fxSource = nullptr, const LayerArranger::PreviewPlane* preview = nullptr);
    void renderMpvObject(MpvObject* mpv, int eyeMode, float angle, const QMatrix4x4& viewMatrix, const QMatrix4x4& projectionMatrix);


    void updateLayers();
    // includeCluxPreview=false keeps the C-Lux preview overlay out of this pass; the NDI capture
    // path uses it so the broadcast never contains the overlay, and re-applies it on top after
    // publishing (see renderFrame).
    std::vector<std::weak_ptr<BaseLayer>> m_lastRenderStack; // of renderLayers()
    using Arrangement = std::vector<LayerArranger::PreviewPlane>;
    void setArrangementPreview(Arrangement planes, const QRect &viewport = {}, const QMatrix4x4 &view = {},
                               const QMatrix4x4 &projection = {}, const QMatrix4x4 &sphere = {});
    void renderLayers(float angle, const QMatrix4x4& viewMatrix, const QMatrix4x4& projectionMatrix,
                      bool includeCluxPreview = true, bool includePointer = true,
                      const Arrangement *preview = nullptr);

#ifdef CLUX_SUPPORT
    // C-Lux preview overlay helpers (render thread).
    void renderCluxPreview(float angle, const QMatrix4x4& viewMatrix, const QMatrix4x4& projectionMatrix);
    void ensureCluxDiskTexture(int nLights);
#endif

    void reportSwap();

    Q_INVOKABLE void init();
    Q_INVOKABLE void paint();

    void setViewportRect(const QRect& rect);
    void setItemVisible(bool visible);
    void shutdown();

Q_SIGNALS:
    void initialized();
    void snapshotReady(const QImage& image);

private:
    void createShaders();
    void renderQuad();

    // True when the layers are projected by the lens shaders (fisheye or sphere view) from
    // their world-space model matrices instead of through the perspective camera.
    bool lensProjection() const { return m_renderAsFisheye || m_renderAsSphere; }
    // Pushes the lens selection and the sphere view camera to the fisheye programs.
    void applyLensUniforms(const QMatrix4x4& viewMatrix, const QMatrix4x4& projectionMatrix);

    // Region of the framebuffer actually rendered into. In fisheye mode this is the largest
    // centered square inside the item rect, so the fulldome image keeps a 1:1 aspect ratio.
    QRect renderViewportRect() const;

    // Body of paint(): renders the view (when visible) and the mirror output.
    void renderFrame();
    // Publish the unmodified NDI frame if requested, then draw or blit the local view.
    void renderView();
    void renderLocalView();
    // Renders the layers into the next mirror texture and publishes it, or releases the mirror
    // target when no mirror needs it.
    void renderMirror();
    bool mirrorRequested() const { return m_mirrorLink && m_mirrorRequestedWidth > 0 && m_mirrorRequestedHeight > 0; }
    bool snapshotRequested() const { return m_snapshotWidth > 0 && m_snapshotHeight > 0; }
    void renderSnapshot();
    bool ensureMirrorTarget();
    void releaseMirrorTarget();
    // Creates/resizes the capture target to the requested size. Returns false when there is
    // nothing usable to render into.
    bool ensureNdiTarget();
    void releaseNdiTarget();
    // Scales the capture target into the largest centered rect inside the item rect that
    // preserves the capture aspect ratio.
    void blitNdiTargetToScreen(GLuint targetFramebuffer);

    QQuickWindow* m_window = nullptr;
    bool m_initialized = false;
    // Removed slide layers are destroyed in init() of this renderer (see LayerGraveyard).
    bool m_graveyardAttached = false;

    // Camera matrices (set from QML camera properties)
    QMatrix4x4 m_viewMatrix;
    QMatrix4x4 m_projectionMatrix;
    Arrangement m_arrangement;
    QRect m_arrangementViewport;
    QMatrix4x4 m_arrangementView;
    QMatrix4x4 m_arrangementProjection;
    QMatrix4x4 m_arrangementSphere;
    std::unique_ptr<PlaneGrid> m_previewPlane;

    // Mesh parameters
    double m_meshRadius;
    double m_meshFov;
    double m_meshAngle;

    // Primary layers (background + foreground image, mpv video and overlay)
    std::shared_ptr<ImageLayer> m_backgroundImageLayer;
    std::shared_ptr<ImageLayer> m_foregroundImageLayer;
    std::shared_ptr<ImageLayer> m_overlayImageLayer;
    std::vector<std::shared_ptr<BaseLayer>> m_layers;
    std::string m_backgroundImageFile;
    std::string m_foregroundImageFile;
    bool m_backgroundImageDirty = false;
    bool m_foregroundImageDirty = false;
    MpvObject* m_mpvObject = nullptr;

    // Shader programs and their uniform locations, in two variants: [0] renders layers
    // without post effects exactly as before, [1] adds the post effects and is only used
    // for layers with an effect turned on (see cplay::anim::postGlsl()).
    struct ShaderVariant {
        // Shader programs (Qt equivalents)
        std::unique_ptr<QOpenGLShaderProgram> videoPrg;
        std::unique_ptr<QOpenGLShaderProgram> meshPrg;
        std::unique_ptr<QOpenGLShaderProgram> EACPrg;
        std::unique_ptr<QOpenGLShaderProgram> fisheyePrg;
        std::unique_ptr<QOpenGLShaderProgram> fisheyeEACPrg;

        // Shader uniform locations - video
        int videoAlphaLoc = -1;
        int videoEyeModeLoc = -1;
        int videoFlipYLoc = -1;
        int videoStereoscopicModeLoc = -1;
        int videoRoi = -1;

        // Shader uniform locations - mesh
        int meshAlphaLoc = -1;
        int meshEyeModeLoc = -1;
        int meshFlipYLoc = -1;
        int meshMatrixLoc = -1;
        int meshOutsideLoc = -1;
        int meshStereoscopicModeLoc = -1;
        int meshRoi = -1;
        int meshCropDiscardLoc = -1;

        // Shader uniform locations - EAC
        int EACAlphaLoc = -1;
        int EACFlipYLoc = -1;
        int EACMatrixLoc = -1;
        int EACScaleLoc = -1;
        int EACOutsideLoc = -1;
        int EACVideoWidthLoc = -1;
        int EACVideoHeightLoc = -1;
        int EACFlipUpDownLoc = -1;
        int EACEyeModeLoc = -1;
        int EACStereoscopicModeLoc = -1;

        // Shader uniform locations - fisheye
        int fisheyeAlphaLoc = -1;
        int fisheyeEyeModeLoc = -1;
        int fisheyeFlipYLoc = -1;
        int fisheyeStereoscopicModeLoc = -1;
        int fisheyeMatrixLoc = -1;
        int fisheyeOutsideLoc = -1;
        int fisheyeHalfFovLoc = -1;
        int fisheyeRoi = -1;
        int fisheyeCropDiscardLoc = -1;

        // Shader uniform locations - fisheye EAC
        int fisheyeEACAlphaLoc = -1;
        int fisheyeEACEyeModeLoc = -1;
        int fisheyeEACFlipYLoc = -1;
        int fisheyeEACStereoscopicModeLoc = -1;
        int fisheyeEACMatrixLoc = -1;
        int fisheyeEACOutsideLoc = -1;
        int fisheyeEACHalfFovLoc = -1;
        int fisheyeEACScaleLoc = -1;
        int fisheyeEACVideoWidthLoc = -1;
        int fisheyeEACVideoHeightLoc = -1;
        int fisheyeEACFlipUpDownLoc = -1;

        cplay::anim::MaskUniformLocations videoMaskLocs;
        cplay::anim::MaskUniformLocations meshMaskLocs;
        cplay::anim::MaskUniformLocations EACMaskLocs;
        cplay::anim::MaskUniformLocations fisheyeMaskLocs;
        cplay::anim::MaskUniformLocations fisheyeEACMaskLocs;
    };
    std::array<ShaderVariant, 2> m_shaderVariants;
    // Variant in use: the plain one, except while renderLayer() draws a layer with post effects.
    ShaderVariant *m_sv = &m_shaderVariants[0];
    void createShaderVariant(bool postEffects);
    // Restores neutral mask/quad uniforms after an animated layer so other draws are unaffected.
    void resetAnimUniforms();
    // Meshes
    std::unique_ptr<DomeGrid> m_domeMesh;
    DomePointerLayer m_pointerLayer;
    // Wider dome mesh for fisheye-crop layers (BaseLayer::FisheyeCropMeshFov).
    std::unique_ptr<DomeGrid> m_cropMesh;
    std::unique_ptr<DomeGrid> m_domeMaskMesh;
    std::unique_ptr<SphereGrid> m_sphereMesh;
    bool m_meshesDirty = false;
    unsigned int m_maskTexture = 0;
    // Particle entrance/exit effects; each renderLayers() call is a frame for them.
    cplay::anim::ParticleCompositor m_particles;
    uint64_t m_particleFrame = 0;

    // Quad rendering
    QOpenGLVertexArrayObject m_quadVAO;
    QOpenGLBuffer m_quadVBO;

    QRect m_viewportRect;
    bool m_itemVisible = false;
    bool m_shuttingDown = false;
    bool m_renderAsFisheye = false;
    bool m_renderAsSphere = false;
    QMatrix4x4 m_sphereRotation;
    float m_sphereDistance = 3.5f;

#ifdef CLUX_SUPPORT
    // C-Lux preview overlay (render thread). The live light colors are baked into a dome-grid
    // disk texture on the CPU: each pixel stores the color of the light at its azimuth plus a
    // radial alpha (1.0 at the rim fading to 0 at the center), so it can be drawn with the
    // existing dome/fisheye programs without any new shaders.
    bool m_cluxPreviewVisible = false;
    int m_cluxNLights = 0;
    std::vector<unsigned char> m_cluxFrameBytes;   // nLights * 3, latest RGB values (0..255)
    bool m_cluxColorsDirty = false;
    unsigned int m_cluxDiskTexture = 0;            // N x N RGBA8 disk texture
    std::vector<int> m_cluxPixelLight;             // per-pixel light index (-1 outside the disk)
    std::vector<unsigned char> m_cluxPixelAlpha;   // per-pixel radial alpha (0..255)
    int m_cluxPixelMapNLights = 0;                 // nLights the pixel map was built for
    std::vector<unsigned char> m_cluxTexData;      // staging buffer (N*N*4 bytes)
#endif

    // NDI capture target. The requested state is written from the GUI thread and read on
    // the render thread, the allocated state is only touched on the render thread.
    QMatrix4x4 m_ndiProjectionMatrix;
    std::atomic_bool m_ndiCaptureEnabled = false;
    std::atomic_int m_ndiRequestedWidth = 0;
    std::atomic_int m_ndiRequestedHeight = 0;
    GLuint m_ndiFbo = 0;
    GLuint m_ndiTexture = 0;
    int m_ndiWidth = 0;
    int m_ndiHeight = 0;

    // Mirror output. The requested size and projection are set in sync(), the framebuffers
    // (one per link texture) are only touched on the render thread.
    std::shared_ptr<LayersRendererMirrorLink> m_mirrorLink;
    QMatrix4x4 m_mirrorProjectionMatrix;
    int m_mirrorRequestedWidth = 0;
    int m_mirrorRequestedHeight = 0;
    GLuint m_mirrorFbos[2] = {0, 0};
    int m_mirrorWidth = 0;
    int m_mirrorHeight = 0;
    int m_mirrorNext = 0;

    // Pending snapshot, set in sync() and cleared once rendered.
    QMatrix4x4 m_snapshotProjectionMatrix;
    int m_snapshotWidth = 0;
    int m_snapshotHeight = 0;
};

class LayersRendererQtItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(float fieldOfView READ fieldOfView WRITE setFieldOfView NOTIFY cameraChanged)
    Q_PROPERTY(QVector3D cameraPosition READ cameraPosition WRITE setCameraPosition NOTIFY cameraChanged)
    Q_PROPERTY(QVector3D cameraEulerRotation READ cameraEulerRotation WRITE setCameraEulerRotation NOTIFY cameraChanged)
    Q_PROPERTY(double meshRadius MEMBER m_meshRadius READ meshRadius WRITE setMeshRadius NOTIFY meshRadiusChanged)
    Q_PROPERTY(double meshFov MEMBER m_meshFov READ meshFov WRITE setMeshFov NOTIFY meshFovChanged)
    Q_PROPERTY(double meshAngle MEMBER m_meshAngle READ meshAngle WRITE setMeshAngle NOTIFY meshAngleChanged)
    Q_PROPERTY(bool renderAsFisheye MEMBER m_renderAsFisheye READ renderAsFisheye WRITE setRenderAsFisheye NOTIFY renderAsFisheyeChanged)
    // Sphere view: all content mapped on a sphere seen from outside. The pointer rotates the
    // sphere (rotateSphere) instead of the camera, the wheel moves the camera closer or farther.
    Q_PROPERTY(bool renderAsSphere MEMBER m_renderAsSphere READ renderAsSphere WRITE setRenderAsSphere NOTIFY renderAsSphereChanged)
    Q_PROPERTY(QQuaternion sphereRotation READ sphereRotation WRITE setSphereRotation NOTIFY cameraChanged)
    Q_PROPERTY(float sphereDistance READ sphereDistance WRITE setSphereDistance NOTIFY cameraChanged)
    Q_PROPERTY(MpvObject* mpvObject READ mpvObject WRITE setMpvObject NOTIFY mpvObjectChanged)
    Q_PROPERTY(int selectedPlaneLayerIndex READ selectedPlaneLayerIndex NOTIFY planeSelectionChanged)
    Q_PROPERTY(LayerArranger* arrangementPreview READ arrangementPreview WRITE setArrangementPreview NOTIFY arrangementPreviewChanged)
    // When on, Ctrl/Alt/Shift+drag moves the main video (mpvObject) instead of the layer
    // selected in the Layers panel: its plane placement, or its dome/sphere orientation.
    // Main.qml sets it before each drag from UserInterfaceSettings.dragMovesMainVideo.
    Q_PROPERTY(bool mainVideoDragTarget READ mainVideoDragTarget WRITE setMainVideoDragTarget NOTIFY mainVideoDragTargetChanged)

#ifdef CLUX_SUPPORT
    // C-Lux preview overlay toggle + live frame (driven from the CLux UI / client).
    Q_PROPERTY(bool cluxPreviewVisible MEMBER m_cluxPreviewVisible READ cluxPreviewVisible WRITE setCluxPreviewVisible NOTIFY cluxPreviewVisibleChanged)
    Q_PROPERTY(QVariantList cluxPreviewFrame MEMBER m_cluxPreviewFrame WRITE setCluxPreviewFrame)
#endif

public:
    LayersRendererQtItem();
    ~LayersRendererQtItem() override;

    LayerArranger *arrangementPreview() const { return m_arrangementPreview; }
    void setArrangementPreview(LayerArranger *preview);
    Q_SIGNAL void arrangementPreviewChanged();

    float fieldOfView() const;
    void setFieldOfView(float fov);

    QVector3D cameraPosition() const;
    void setCameraPosition(const QVector3D& pos);

    QVector3D cameraEulerRotation() const;
    void setCameraEulerRotation(const QVector3D& rot);

    double meshRadius() const;
    void setMeshRadius(double value);

    double meshFov() const;
    void setMeshFov(double value);

    double meshAngle() const;
    void setMeshAngle(double value);

    bool renderAsFisheye() const;
    void setRenderAsFisheye(bool value);

    bool renderAsSphere() const;
    void setRenderAsSphere(bool value);

    QQuaternion sphereRotation() const;
    void setSphereRotation(const QQuaternion& rotation);

    // Camera distance from the sphere centre, in sphere radii.
    float sphereDistance() const;
    void setSphereDistance(float distance);

    // Sphere view interaction: a pointer delta in pixels turns the sphere about the screen
    // axes so its surface follows the pointer, a wheel delta (angleDelta.y) zooms, and the
    // reset restores the default pose.
    Q_INVOKABLE void rotateSphere(float dx, float dy);
    Q_INVOKABLE void zoomSphere(float wheelDelta);
    Q_INVOKABLE void resetSphereView();

#ifdef CLUX_SUPPORT
    bool cluxPreviewVisible() const;
    void setCluxPreviewVisible(bool visible);
    void setCluxPreviewFrame(const QVariantList& frame);
#endif

    // NDI output of the 3D view. The size follows the configured resolution tier and the
    // camera mode (16:9 for perspective and sphere view, 1:1 for fisheye).
    void setNdiCaptureEnabled(bool enabled);
    bool isNdiCaptureEnabled() const;
    unsigned int ndiTextureId() const;
    int ndiWidth() const;
    int ndiHeight() const;

    // Output shared with a LayersMirrorQtItem showing this view in another window.
    std::shared_ptr<LayersRendererMirrorLink> mirrorLink() const;

    // Renders one frame of the view offscreen with the active camera (perspective, fisheye or
    // sphere view), 16:9 or square for fisheye, also while hidden. Delivered by snapshotReady.
    Q_INVOKABLE bool requestSnapshot(int width);

    MpvObject* mpvObject() const;
    void setMpvObject(MpvObject* mpv);

    int selectedPlaneLayerIndex() const;

    bool mainVideoDragTarget() const;
    void setMainVideoDragTarget(bool value);

    // Moving of 3D-grid layers in the view. The selected layer comes from the Layers panel
    // (setPlaneSelectionByIndex); no hit testing is done in the 3D view. subLayer > 0 selects
    // that sublayer (1-based, e.g. a duplicate) of the row instead of the row's own layer.
    // Ctrl/Alt/Shift+drag all manipulate the selected layer with an operation chosen per
    // modifier combo in the Presentation settings: flat layers (GridMode::Plane) support
    // aiming, horizontal/vertical moving, resizing and distance moving; spheres rotate with
    // the pointer delta since press (X -> yaw, Y -> pitch), domes in yaw only (X).
    // Coordinates are logical pixels in this item's space, origin top-left, y pointing down.
    Q_INVOKABLE void setPlaneSelectionByIndex(int index, int subLayer = 0);    // sync selection from the Layers panel; -1 clears (2D rows clear too)
    Q_INVOKABLE bool beginLayerDrag(int action, float x, float y);   // start a modifier+drag layer operation (see kDrag* values in the .cpp); true if it can run from this point
    Q_INVOKABLE bool dragPlaneTo(float x, float y);          // continue an active layer drag; returns true when parameters changed
    Q_INVOKABLE void endPlaneDrag();                         // finish an active layer drag

    // Speaker placement for the spatial audio mapping (Audio mapping dialog). Directions are
    // azimuth/elevation in degrees in the dome frame (no dome tilt), drawn on the dome surface.
    // projectDomeDirection returns {visible, x, y} in this item's pixel space for the current
    // camera (perspective, fisheye or sphere view); domeDirectionAtPoint returns {valid, azimuth, elevation}
    // for the dome point under a pixel.
    Q_INVOKABLE QVariantMap projectDomeDirection(double azimuthDeg, double elevationDeg) const;
    Q_INVOKABLE QVariantMap domeDirectionAtPoint(float x, float y) const;
    // The same for speakers along the circular screen of the circular surface mapping:
    // degrees on the screen and height in cm, drawn on the unwrapped 360 degree strip at the
    // distance of the circular layers. circularPointAtPoint returns {valid, degrees, height}.
    Q_INVOKABLE QVariantMap projectCircularPoint(double degrees, double heightCm) const;
    Q_INVOKABLE QVariantMap circularPointAtPoint(float x, float y) const;
    // Speaker array share (percent) of each array speaker for the layer selected in the Layers panel.
    Q_INVOKABLE QVariantList audioSharesForSelectedLayer() const;

    Q_INVOKABLE void sync();
    Q_INVOKABLE void cleanup();
    static void beginShutdown();
    static bool isShuttingDown();
    static std::mutex& layerAccessMutex();

Q_SIGNALS:
    void layerChanged();
    void cameraChanged();
    void meshRadiusChanged();
    void meshFovChanged();
    void meshAngleChanged();
    void renderAsFisheyeChanged();
    void renderAsSphereChanged();
#ifdef CLUX_SUPPORT
    void cluxPreviewVisibleChanged();
#endif
    void mpvObjectChanged();
    void planeSelectionChanged();
    void mainVideoDragTargetChanged();
    // The requested snapshot, a null image when it could not be rendered.
    void snapshotReady(const QImage& image);

private:
    Q_INVOKABLE void handleWindowChanged(QQuickWindow* win);
    void releaseResources() override;

    void updateCameraMatrices();
    // View/projection of the active camera for a target of the given size: the perspective
    // camera, or the sphere view camera outside the sphere.
    void activeCameraMatrices(float widthPx, float heightPx, QMatrix4x4& viewMatrix, QMatrix4x4& projectionMatrix) const;
    // Sphere view: dome-frame direction (unit length, no dome tilt) of the sphere point under a
    // pixel. False when the pixel misses the sphere.
    bool sphereDirectionAtPoint(float x, float y, QVector3D& direction) const;

    // Recomputes the NDI target size from the resolution setting and the camera mode, and
    // pushes it (together with the matching projection) to the renderer.
    void updateNdiTarget();
    // Takes the size requested by the mirror (square for fisheye) and pushes it to the renderer.
    void updateMirrorTarget();

    // Dragging helpers (GUI thread, pure CPU math on the live camera state).
    bool rayFromScreenPoint(float x, float y, QVector3D& origin, QVector3D& direction) const;
    // Azimuth/elevation the pointer aims a plane at, for a plane at planeDistanceCm.
    bool aimAtScreenPointLocked(double planeDistanceCm, float x, float y, double& azimuthDeg, double& elevationDeg) const;
    // Azimuth/elevation (dome frame) of the point where the view ray through a pixel meets a
    // sphere of radius radiusM around the dome centre (perspective camera).
    bool domeAnglesAtScreenPoint(float x, float y, double radiusM, double& azimuthDeg, double& elevationDeg) const;
    // Largest centred square inside the item: the fisheye (fulldome) image area.
    QRectF fisheyeSquare() const;
    // Pixel position of a dome-frame point (metres, no dome tilt) for the current camera.
    QVariantMap projectDomePoint(const QVector3D& point) const;
    cplay::circular::Mapping circularScreenMapping() const;
    double circularScreenDistanceCm() const;
    void setSelectedPlaneLayer(std::shared_ptr<BaseLayer> layer, int index, std::shared_ptr<BaseLayer> owner = nullptr);
    // True when the selected layer still exists in the current slide; clears a stale selection
    // (slide switched or layer removed) so the next drag starts clean. Caller holds the lock.
    bool selectedLayerStillValidLocked();
    // Pointer sensitivity for flat-layer drags in cm per pixel, derived from the camera FOV and
    // the plane's distance from it, so that resizing/distance drags track the pointer on screen.
    double planeMoveCmPerPixelLocked(double planeDistanceCm) const;
    // Placement of a flat plane, as the renderer transforms it (angles in degrees, cm).
    struct PlanePose {
        double azimuth = 0.0;
        double elevation = 0.0;
        double roll = 0.0;
        double horizontal = 0.0;
        double vertical = 0.0;
        double distance = 0.0;
    };
    // Screen-space projection (pixels per cm) of a plane's own horizontal and vertical axes, so
    // horizontal/vertical move drags follow the pointer exactly regardless of the plane's
    // orientation (azimuth/elevation/roll) or the camera pose. Each pair gives the pointer delta
    // (dx right, dy down) that a unit change of the parameter produces on screen. circularLayer
    // is the layer when it is mapped on the circular screen (its copies are considered), else
    // null. Caller holds the lock when a layer is passed.
    void planeMoveAxesLocked(const PlanePose& pose, const BaseLayer* circularLayer,
                             double& rightPerCmH, double& downPerCmH,
                             double& rightPerCmV, double& downPerCmV) const;
    // The main video (mpvObject) as drag target: its grid mode as rendered (grid 0 shows with
    // the background grid on the master), and the drag start/continue for it (GUI thread).
    int mainVideoGridMode() const;
    bool beginMainVideoDrag(int action, float x, float y);
    bool dragMainVideoTo(float x, float y);

    // 3D-grid layer selection and drag state (GUI thread only).
    std::shared_ptr<BaseLayer> m_selectedPlaneLayer;
    // The row's layer owning m_selectedPlaneLayer when a sublayer is selected, otherwise null.
    std::shared_ptr<BaseLayer> m_selectedPlaneOwner;
    std::weak_ptr<BaseLayer> m_poseEditLayer;
    // The placement of m_selectedPlaneLayer at press time, to make the drag undoable.
    BaseLayer::Placement m_dragStartPlacement;
    int m_selectedPlaneIndex = -1;
    bool m_planeDragActive = false;
    bool m_mainVideoDragTarget = false;
    // True while a drag started with the main video as target runs (m_planeDragActive is set too).
    bool m_mainVideoDragActive = false;
    int m_mainVideoDragGrid = 0;   // main video grid mode at press time
    // Which layer-drag operation is active while m_planeDragActive (see the kDrag* values in
    // the .cpp): decides which grid parameters dragPlaneTo() updates. -1 when no drag.
    int m_planeDragAction = -1;
    double m_grabAzimuthOffsetDeg = 0.0;
    double m_grabElevationOffsetDeg = 0.0;
    // Sphere/dome drag state: rotation is mapped from the pointer delta since press.
    float m_dragStartX = 0.0f, m_dragStartY = 0.0f;
    double m_dragStartPitchDeg = 0.0;   // rotate().x at press time
    double m_dragStartYawDeg = 0.0;     // rotate().y at press time
    // Flat-layer drag state for the horizontal/vertical move modes: plane offsets (cm) at
    // press time and the pointer sensitivity derived from the camera FOV and layer distance,
    // so that dragging moves the layer with the pointer on screen.
    double m_planeDragStartCentreDegrees = 180.0;
    double m_planeDragStartHorizontalCm = 0.0;
    double m_planeDragStartVerticalCm = 0.0;
    double m_planeMoveCmPerPixel = 1.0;
    // Screen-space projection of the plane's own axes captured at press time (pixels per cm),
    // used by the horizontal/vertical move modes so the layer tracks the pointer for any plane
    // orientation: (dx right, dy down) produced by a +1 cm change of plane horizontal/vertical.
    double m_planeDragRightPerCmH = 0.0;
    double m_planeDragDownPerCmH = 0.0;
    double m_planeDragRightPerCmV = 0.0;
    double m_planeDragDownPerCmV = 0.0;
    // Flat-layer size/distance drag baselines captured at press time (cm): plane width/height
    // for the resize action and plane distance for the move-distance action.
    double m_planeDragStartWidthCm = 0.0;
    double m_planeDragStartHeightCm = 0.0;
    double m_planeDragStartDistanceCm = 0.0;

    LayersRendererQtOpenGLObject* m_renderer;
    QPointer<LayerArranger> m_arrangementPreview;
    QTimer* m_timer;
    QPointer<QQuickWindow> m_connectedWindow;

    float m_fieldOfView;
    QVector3D m_cameraPosition;
    QVector3D m_cameraEulerRotation;

    double m_meshRadius;
    double m_meshFov;
    double m_meshAngle;

    bool m_renderAsFisheye = false;
    bool m_renderAsSphere = false;
    QQuaternion m_sphereRotation;
    float m_sphereDistance = 3.5f;

#ifdef CLUX_SUPPORT
    // C-Lux preview overlay (GUI thread), pushed to the renderer in sync().
    bool m_cluxPreviewVisible = false;
    QVariantList m_cluxPreviewFrame;
#endif

    bool m_ndiCaptureEnabled = false;
    int m_ndiWidth = 0;
    int m_ndiHeight = 0;

    std::shared_ptr<LayersRendererMirrorLink> m_mirrorLink;
    int m_mirrorWidth = 0;
    int m_mirrorHeight = 0;

    // Width of the requested snapshot, passed to the renderer in the next sync(); 0 = none.
    int m_snapshotWidth = 0;

    MpvObject* m_mpvObject = nullptr;

    static std::atomic_bool s_shuttingDown;
    static std::mutex s_layerAccessMutex;
};

// Shows the 3D view of a LayersRendererQtItem in another window (the floating window). The
// source renders the scene for this item's size and camera mode (see LayersRendererMirrorLink),
// so the layers are still updated only once per frame by the source.
class LayersMirrorQtItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(LayersRendererQtItem* source READ source WRITE setSource NOTIFY sourceChanged)

public:
    LayersMirrorQtItem(QQuickItem* parent = nullptr);
    ~LayersMirrorQtItem() override;

    LayersRendererQtItem* source() const;
    void setSource(LayersRendererQtItem* source);

Q_SIGNALS:
    void sourceChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

private:
    // Publishes this item's size in physical pixels to the source while visible, 0 otherwise.
    void updateRequest();

    QPointer<LayersRendererQtItem> m_source;
    std::shared_ptr<LayersRendererMirrorLink> m_link;
    QTimer m_timer;

    // Texture wrapped by the current node (render thread, in updatePaintNode only).
    GLuint m_shownTexture = 0;
    QSize m_shownSize;
};

#endif // LAYERSRENDERERQTITEM_H
