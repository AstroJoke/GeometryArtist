#pragma once

#ifdef GA_APP_MESH_IMPORT
#include "GAFileUseCases.h"
#endif

#ifdef GA_APP_SPATIAL_PREVIEW
enum class GALegacyPoseReplayMode;
struct GAHelicalMeshRequest;
struct GAMeshInputRepairOptions;
#include "GABunnyRunSettings.h"
#include "GAPoseCutSettings.h"
#include "GARandomDemoSettings.h"
#include "GAViewTypes.h"
#include "GASpatialPlacementSettings.h"
#include <array>
#include <optional>
#endif

#include <QMainWindow>
#include <memory>

class QActionGroup;
class Ui_Geometry_artist_mainwindow;

namespace geomart
{
class GeometryArtistMain : public QMainWindow
{
    Q_OBJECT

public:
    explicit GeometryArtistMain(QWidget* parent = nullptr, Qt::WindowFlags flags = {});
    ~GeometryArtistMain() override;

    GeometryArtistMain(const GeometryArtistMain&) = delete;
    GeometryArtistMain& operator=(const GeometryArtistMain&) = delete;
    GeometryArtistMain(GeometryArtistMain&&) = delete;
    GeometryArtistMain& operator=(GeometryArtistMain&&) = delete;

#ifdef GA_APP_MESH_IMPORT
    // Configure before importing. Replacing the plugin after import is rejected.
    [[nodiscard]] bool initializeFileImport(const QString& pluginPath);
    [[nodiscard]] QString fileImportError() const;
    [[nodiscard]] GAImportResult importFile(const QString& filePath);
    [[nodiscard]] std::size_t artifactCount() const noexcept;
    [[nodiscard]] std::size_t dataObjectCount() const noexcept;

public Q_SLOTS:
    void openFile();
#endif

#ifdef GA_APP_SPATIAL_PREVIEW
public:
    [[nodiscard]] bool applySpatialViewCommand(const GAViewCommand& command);
    [[nodiscard]] std::optional<std::array<double, 16>> spatialCameraMatrix() const;
    [[nodiscard]] bool runDemoReplay(const QString& path, const QString& legacyPoses = {}, GALegacyPoseReplayMode mode = {});
    [[nodiscard]] bool generateHelicalMesh(const GAHelicalMeshRequest& request);
    [[nodiscard]] QString helicalMeshError() const;
    [[nodiscard]] bool repairSelectedMesh(const GAMeshInputRepairOptions& options);
    [[nodiscard]] QString meshRepairError() const;
    [[nodiscard]] bool exportSpatialOperand(const QString& path, bool positioned = false);
    [[nodiscard]] bool exportPositionedOperand(const QString& path);
    [[nodiscard]] bool exportSpatialMesh(const QString& path, bool unite = false);
    [[nodiscard]] bool exportRepairedSpatialMesh(const QString& path, const GAMeshInputRepairOptions& options);
    [[nodiscard]] QString spatialMeshExportError() const;
    [[nodiscard]] bool exportDemoReplay(const QString& path);
    [[nodiscard]] bool exportDemoReport(const QString& path);
    [[nodiscard]] bool exportKeyboardInputReport(const QString& path);
    [[nodiscard]] bool exportPoseReport(const QString& path);
    [[nodiscard]] bool runRandomDemo(GARandomDemoSettings settings = {});
    [[nodiscard]] bool replayRandomDemo(const QString& path);
    [[nodiscard]] bool exportRandomReplay(const QString& path);
    [[nodiscard]] bool runBunnyDemo(GABunnyRunSettings settings = {});
    [[nodiscard]] bool runSphereDemo(unsigned level = 1, unsigned partitionDepth = 1);
    [[nodiscard]] bool subtractPositionedOperand();
    [[nodiscard]] bool canRestoreInitialStock() const;
    [[nodiscard]] bool restoreInitialStock();
    [[nodiscard]] bool mergeSpatialPartitions();
    enum class KeyboardCutMode
    {
        ConvexSweep,
        EndpointCut
    };
    static constexpr double DefaultKeyboardCutStep = 0.1;
    [[nodiscard]] bool setKeyboardCutEnabled(bool enabled, double step = DefaultKeyboardCutStep,
                                             KeyboardCutMode mode = KeyboardCutMode::ConvexSweep);
    [[nodiscard]] bool keyboardCutEnabled() const;
    [[nodiscard]] std::optional<std::array<double, 3>> spatialJogPosition() const;
    [[nodiscard]] bool setStockPlacement(const GASpatialPlacementSettings& settings);
    [[nodiscard]] bool placeSelectedOperand(const GASpatialPlacementSettings& settings, bool reusePositioned = false);
    [[nodiscard]] bool runSelectedPoseCut(const GAPoseCutSettings& settings);
    [[nodiscard]] std::size_t publishedPoseCount() const;
    [[nodiscard]] bool previewSelectedMesh();
    [[nodiscard]] bool subtractSelectedMesh();
    [[nodiscard]] bool subdividePreview(unsigned depth = 1);
    [[nodiscard]] std::optional<std::array<float, 16>> spatialOperandModel() const;
    [[nodiscard]] bool spatialPreviewPending() const;
    [[nodiscard]] QString spatialPreviewError() const;
    [[nodiscard]] std::size_t displayedMeshCount() const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
#endif

private:
    void createWorkspace();
    void configureMenuBar();
    void connectActions();

#ifdef GA_APP_SPATIAL_PREVIEW
    void initializePreviewSessions();
    void addDisplayActions();
    void addPlacementActions();
    void addPoseCutAction();
    void addMeshActions();
    void addReportActions();
    void addRandomReplayExportAction();
    void addCameraActions();
    void connectCuttingActions();
    void publishMeshJobs();
    bool advanceDemos();
    bool startStockExport(const QString& path, bool unite, const GAMeshInputRepairOptions* repair);
    bool submitSelectedSpatialMesh(bool replace);
    QString reportPath(const QString& title, const QString& suggestedName, bool includeSlowSteps = false);
    void pumpSpatialPreview();
    void updatePoseProgress();
    void refreshSpatialFrame();
#endif
    class Impl;
    std::unique_ptr<Impl> impl_;
    Ui_Geometry_artist_mainwindow* ui_ = nullptr;
    QActionGroup* actgrpShading_ = nullptr;
};
} // namespace geomart
