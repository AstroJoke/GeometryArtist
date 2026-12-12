#ifdef GA_APP_SPATIAL_PREVIEW
#include "GAQtDemoActions.h"
#include "GALegacyPoseCsv.h"
#include "geometry_artist_main.h"
#include "GABunnyDemoController.h"
#include "GASphereDemoRecipe.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QSpinBox>
#include <QStatusBar>
#include <limits>

namespace geomart
{
namespace
{

void addRandomActions(GeometryArtistMain& window, QMenu& edit)
{
    auto* random = new QAction(GeometryArtistMain::tr("Run random pose demo..."), &window);
    random->setObjectName("actionRunRandomDemo");
    edit.addAction(random);
    QObject::connect(random, &QAction::triggered, &window,
            [&window]
            {
                if (window.spatialPreviewPending())
                {
                    window.statusBar()->showMessage(GeometryArtistMain::tr("Wait for the current operation."));
                    return;
                }
                GARandomDemoSettings settings;
                QDialog dialog(&window);
                dialog.setObjectName("randomPoseDialog");
                dialog.setWindowTitle(GeometryArtistMain::tr("Random pose demo"));
                QFormLayout layout(&dialog);
                QLabel note(GeometryArtistMain::tr("Replaces the preview with a cube and cuts it at each pose.\n"
                               "Export the replay to save the stock, cutter, and poses."));
                layout.addRow(&note);
                QDoubleSpinBox seed;
                seed.setObjectName("randomSeed");
                seed.setDecimals(0);
                seed.setRange(0, std::numeric_limits<std::uint32_t>::max());
                seed.setValue(settings.seed);
                layout.addRow(GeometryArtistMain::tr("Seed"), &seed);
                QSpinBox count;
                count.setObjectName("randomPoses");
                count.setRange(1, GARandomDemoSettings::MaximumPoses);
                count.setValue(static_cast<int>(settings.poses));
                layout.addRow(GeometryArtistMain::tr("Poses"), &count);
                QSpinBox depth;
                depth.setObjectName("randomDepth");
                depth.setRange(0, GARandomDemoSettings::MaximumPartitionDepth);
                depth.setValue(settings.partitionDepth);
                layout.addRow(GeometryArtistMain::tr("Octree depth"), &depth);
                QDoubleSpinBox rotation;
                rotation.setObjectName("randomRotation");
                rotation.setRange(0, 180);
                rotation.setValue(settings.rotationDegrees);
                layout.addRow(GeometryArtistMain::tr("Maximum local rotation (degrees)"), &rotation);
                QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                layout.addRow(&buttons);
                QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                if (dialog.exec() != QDialog::Accepted)
                    return;
                settings.seed = static_cast<std::uint32_t>(seed.value());
                settings.poses = static_cast<std::size_t>(count.value());
                settings.partitionDepth = static_cast<unsigned>(depth.value());
                settings.rotationDegrees = rotation.value();
                (void)window.runRandomDemo(settings);
            });
    auto* replay = new QAction(GeometryArtistMain::tr("Run random replay..."), &window);
    replay->setObjectName("actionReplayRandomDemo");
    edit.addAction(replay);
    QObject::connect(replay, &QAction::triggered, &window,
            [&window]
            {
                if (window.spatialPreviewPending())
                {
                    window.statusBar()->showMessage(GeometryArtistMain::tr("Wait for the current operation."));
                    return;
                }
                const auto path = QFileDialog::getOpenFileName(&window, GeometryArtistMain::tr("Run random replay (replaces preview)"), {},
                                                               GeometryArtistMain::tr("GA random replay (*.garandom)"));
                if (!path.isEmpty())
                    (void)window.replayRandomDemo(path);
            });
}

void addBunnyAction(GeometryArtistMain& window, QMenu& edit)
{
    auto* bunny = new QAction(GeometryArtistMain::tr("Run Bunny demo..."), &window);
    bunny->setObjectName("actionRunBunnyDemo");
    edit.addAction(bunny);
    QObject::connect(bunny, &QAction::triggered, &window,
            [&window]
            {
                if (window.spatialPreviewPending())
                {
                    window.statusBar()->showMessage(GeometryArtistMain::tr("Wait for the current operation."));
                    return;
                }
                const GABunnyRunSettings defaults;
                QDialog dialog(&window);
                dialog.setObjectName("bunnyRunDialog");
                dialog.setWindowTitle(GeometryArtistMain::tr("Bunny carving demo"));
                QFormLayout layout(&dialog);
                QLabel explanation(
                    GeometryArtistMain::tr("Planning replaces the preview with new stock when it succeeds.\n"
                       "Bunny scan courtesy of Stanford University Computer Graphics Laboratory."));
                layout.addRow(&explanation);
                QComboBox detail;
                detail.setObjectName("bunnyDetail");
                detail.addItems({GeometryArtistMain::tr("Coarse"), GeometryArtistMain::tr("Fine")});
                layout.addRow(GeometryArtistMain::tr("Detail"), &detail);
                QSpinBox depth;
                depth.setObjectName("bunnyDepth");
                depth.setRange(0, GABunnyDemoSettings::MaximumPartitionDepth);
                depth.setValue(defaults.partitionDepth);
                layout.addRow(GeometryArtistMain::tr("Octree depth"), &depth);
                QCheckBox axes;
                axes.setObjectName("bunnyAxes");
                axes.setChecked(defaults.threeAxes);
                layout.addRow(GeometryArtistMain::tr("Alternate Z / X / Y layers (off = fixed Z)"), &axes);
                QCheckBox cut;
                cut.setObjectName("bunnyCut");
                cut.setChecked(defaults.cutDuringReorientation);
                layout.addRow(GeometryArtistMain::tr("Cut at rotation samples"), &cut);
                QDoubleSpinBox angle;
                angle.setObjectName("bunnyAngle");
                angle.setRange(1, 90);
                angle.setValue(defaults.rotationStepDegrees);
                angle.setSuffix(GeometryArtistMain::tr(" degrees"));
                layout.addRow(GeometryArtistMain::tr("Maximum rotation step"), &angle);
                QCheckBox precision;
                precision.setObjectName("bunnyQuantizeInput");
                precision.setChecked(defaults.quantizeInput);
                precision.setToolTip(GeometryArtistMain::tr("Round stock and tool coordinates and pose translations to 1/%1, "
                                        "and quaternion components to 1/%2. Clear to retain binary64 input.")
                                         .arg(GAMeshCarvingPolicy::DefaultCoordinateDenominator)
                                         .arg(GAMeshCarvingPolicy::DefaultQuaternionDenominator));
                layout.addRow(GeometryArtistMain::tr("Use fixed input precision"), &precision);
                const auto updateTurnControls = [&]
                {
                    cut.setEnabled(axes.isChecked());
                    angle.setEnabled(axes.isChecked() && cut.isChecked());
                };
                QObject::connect(&axes, &QCheckBox::toggled, &dialog, updateTurnControls);
                QObject::connect(&cut, &QCheckBox::toggled, &dialog, updateTurnControls);
                QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                layout.addRow(&buttons);
                QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                if (dialog.exec() == QDialog::Accepted)
                    (void)window.runBunnyDemo({static_cast<unsigned>(detail.currentIndex()),
                                        static_cast<unsigned>(depth.value()), axes.isChecked(), cut.isChecked(),
                                        angle.value(), precision.isChecked()});
            });
}

void addSphereAction(GeometryArtistMain& window, QMenu& edit)
{
    auto* sphere = new QAction(GeometryArtistMain::tr("Run Sphere demo..."), &window);
    sphere->setObjectName("actionRunSphereDemo");
    edit.addAction(sphere);
    QObject::connect(sphere, &QAction::triggered, &window,
            [&window]
            {
                if (window.spatialPreviewPending())
                {
                    window.statusBar()->showMessage(GeometryArtistMain::tr("Wait for the current operation."));
                    return;
                }
                bool ok = false;
                const int level = QInputDialog::getInt(
                    &window, GeometryArtistMain::tr("Sphere demo"),
                    GeometryArtistMain::tr("Level 1–10: 32–16,384 cutting planes. Replaces the preview with a new cube."), 1, 1,
                    GASphereDemoSettings::LevelCount, 1, &ok);
                if (!ok)
                    return;
                const int depth =
                    QInputDialog::getInt(&window, GeometryArtistMain::tr("Sphere prepartition"), GeometryArtistMain::tr("Octree depth (0: no prepartition)"), 1, 0,
                                         GASphereDemoSettings::MaximumPartitionDepth, 1, &ok);
                if (ok)
                    (void)window.runSphereDemo(static_cast<unsigned>(level), static_cast<unsigned>(depth));
            });
}

} // namespace

void addDemoMenuActions(GeometryArtistMain& window, QMenu& file, QMenu& edit)
{
    auto* replayDemo = new QAction(GeometryArtistMain::tr("Run demo replay..."), &window);
    replayDemo->setObjectName("actionReplayDemo");
    edit.addAction(replayDemo);
    QObject::connect(replayDemo, &QAction::triggered, &window,
            [&window]
            {
                if (window.spatialPreviewPending())
                    return;
                const auto path = QFileDialog::getOpenFileName(&window, GeometryArtistMain::tr("Run demo replay (replaces preview)"), {},
                                                               GeometryArtistMain::tr("GA demo replay (*.gademo)"));
                if (!path.isEmpty())
                    (void)window.runDemoReplay(path);
            });
    auto addLegacyAction = [&](const QString& title, const char* name, GALegacyPoseReplayMode mode,
                               const QString& csvPrompt)
    {
        auto* action = edit.addAction(title);
        action->setObjectName(name);
        QObject::connect(action, &QAction::triggered, &window, [&window, mode, csvPrompt]
        {
            if (window.spatialPreviewPending())
                return;
            const auto base = QFileDialog::getOpenFileName(&window, GeometryArtistMain::tr("Select stock/tool template (replaces preview)"),
                                                           {}, GeometryArtistMain::tr("GA replay (*.gademo)"));
            if (base.isEmpty())
                return;
            const auto csv = QFileDialog::getOpenFileName(&window, csvPrompt, {}, GeometryArtistMain::tr("Legacy pose CSV (*.csv)"));
            if (!csv.isEmpty())
                (void)window.runDemoReplay(base, csv, mode);
        });
        return action;
    };
    auto* legacy = addLegacyAction(GeometryArtistMain::tr("Run legacy static pose CSV..."), "actionRunLegacyStaticCsv",
                                   GALegacyPoseReplayMode::StaticCuts, GeometryArtistMain::tr("Select legacy static poses (cut=1, sweep=0)"));
    legacy->setToolTip(GeometryArtistMain::tr(
        "Replaces the preview with the template stock and cuts at each absolute CSV pose."));
    addLegacyAction(GeometryArtistMain::tr("Run legacy placement CSV (cuts and non-cut moves)..."),
                    "actionRunLegacyPlacementCsv", GALegacyPoseReplayMode::Placements,
                    GeometryArtistMain::tr("Select legacy placements (cut=0/1, sweep=0)"));
    addLegacyAction(GeometryArtistMain::tr("Run legacy motion CSV (placements and convex sweeps)..."),
                    "actionRunLegacyMotionCsv", GALegacyPoseReplayMode::TranslationSweeps,
                    GeometryArtistMain::tr("Select legacy placements and fixed-orientation sweeps"));
    auto* exportDemo = new QAction(GeometryArtistMain::tr("Export last demo replay..."), &window);
    exportDemo->setObjectName("actionExportDemoReplay");
    file.addAction(exportDemo);
    QObject::connect(exportDemo, &QAction::triggered, &window,
            [&window]
            {
                if (window.spatialPreviewPending())
                    return;
                QFileDialog dialog(&window, GeometryArtistMain::tr("Export last demo replay"));
                dialog.setAcceptMode(QFileDialog::AcceptSave);
                dialog.setNameFilter(GeometryArtistMain::tr("GA demo replay (*.gademo)"));
                dialog.setDefaultSuffix("gademo");
                if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
                    (void)window.exportDemoReplay(dialog.selectedFiles().front());
            });
    addRandomActions(window, edit);
    addBunnyAction(window, edit);
    addSphereAction(window, edit);
}
} // namespace geomart
#endif
