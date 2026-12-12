#include "geometry_artist_main.h"

#ifdef GA_APP_SPATIAL_PREVIEW
#include "GAQtRhiRenderWindow.h"
#include "GAQtSpatialJogInput.h"
#include <QSplitter>
#include <QToolBar>
#include <QToolButton>
#include "GACgalGeometryTestMeshes.h"
#include "IGAMeshInputRepairer.h"
#include "GAHelicalMeshSession.h"
#include <QLabel>
#include <QPushButton>
#include <QPlainTextEdit>
#include "GARandomDemoRecipe.h"
#include "GADemoReplay.h"
#include "GALegacyPoseCsv.h"
#include "GASphereDemoRecipe.h"
#include "GAMeshCarvingRecipe.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <QCheckBox>
#include <QComboBox>
#include <QSpinBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QProgressBar>
#include <QStatusBar>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QThread>
#endif
#include <QAction>
#include <QApplication>
#include <QEventLoop>
#include <QInputDialog>
#include <QFile>
#include <QFileDialog>
#include <QListWidget>
#include <QMenu>
#include <QTemporaryDir>
#include <QTimer>

#include <iostream>
#include <sstream>
#include <stdexcept>

namespace
{
void check(bool condition, const char* message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

void fixture(const QString& path, const QByteArray& content)
{
    QFile file(path);
    check(file.open(QIODevice::WriteOnly), "Cannot create input fixture");
    check(file.write(content) == content.size(), "Cannot write input fixture");
}

#ifdef GA_APP_SPATIAL_PREVIEW
void finishPreview(geomart::GeometryArtistMain& window, int timeoutMs = 10000)
{
    QEventLoop loop;
    QTimer checkTimer, timeout;
    checkTimer.setInterval(5);
    timeout.setSingleShot(true);
    bool expired = false;
    QObject::connect(&checkTimer, &QTimer::timeout, &loop,
                     [&]
                     {
                         if (!window.spatialPreviewPending())
                             loop.quit();
                     });
    QObject::connect(&timeout, &QTimer::timeout, &loop,
                     [&]
                     {
                         expired = true;
                         loop.quit();
                     });
    checkTimer.start();
    timeout.start(timeoutMs);
    if (window.spatialPreviewPending())
        loop.exec();
    check(!expired && !window.spatialPreviewPending(), "Queued Qt wakeup did not finish preview");
}
QByteArray cubeOff(double lo, double hi)
{
    const double points[] = {lo, lo, lo, hi, lo, lo, hi, hi, lo, lo, hi, lo,
                             lo, lo, hi, hi, lo, hi, hi, hi, hi, lo, hi, hi};
    const unsigned faces[] = {0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4,
                              1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6, 3, 0, 4, 3, 4, 7};
    QByteArray result = "OFF\n8 12 0\n";
    for (int i = 0; i < 24; i += 3)
        result += QByteArray::number(points[i]) + " " + QByteArray::number(points[i + 1]) + " " +
                  QByteArray::number(points[i + 2]) + "\n";
    for (int i = 0; i < 36; i += 3)
        result += "3 " + QByteArray::number(faces[i]) + " " + QByteArray::number(faces[i + 1]) + " " +
                  QByteArray::number(faces[i + 2]) + "\n";
    return result;
}
#endif

#ifdef GA_APP_SPATIAL_PREVIEW
void checkLegacyStaticCsv(const QString& plugin, const QString& root)
{
    geomart::GeometryArtistMain window;
    check(window.initializeFileImport(plugin), "Legacy CSV plugin");
    const auto base = root + QString::fromUtf8("/旧轨迹模板.gademo");
    const auto csv = root + QString::fromUtf8("/旧轨迹 输入.csv");
    fixture(base, QByteArray::fromStdString(gaDemoReplay(gaSphereDemoRecipe({1, 0}))));
    fixture(csv, "id,tx,ty,tz,qx,qy,qz,qw,cut\n0,20,20,20,0,0,0,1,1\n");
    check(window.findChild<QAction*>("actionRunLegacyStaticCsv"), "Legacy CSV menu missing");
    check(window.runDemoReplay(base, csv), "Legacy CSV not accepted for background loading");
    check(!window.runDemoReplay(base, csv), "Concurrent legacy CSV accepted");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.publishedPoseCount() == 1 &&
              window.displayedMeshCount() == 1,
          "Legacy static cut failed or inferred connecting sweep");
    const auto converted = root + QString::fromUtf8("/转换后.gademo");
    check(window.exportDemoReplay(converted), "Accepted legacy inputs not exportable");
    QFile saved(converted);
    check(saved.open(QIODevice::ReadOnly), "Converted replay missing");
    const auto text = saved.readAll();
    const auto recipe = gaReadDemoReplay({text.constData(), static_cast<std::size_t>(text.size())});
    check(recipe.metadata.scenario == "legacy_static_csv" && recipe.motion.waypoints.size() == 1 &&
              recipe.motion.waypoints.front().translation.x == 20,
          "Converted replay omitted actual CSV input");
    const auto camera = window.spatialCameraMatrix();
    fixture(csv, "id,tx,ty,tz,qx,qy,qz,qw,cut\n0,0,0,0,0,0,0,1,0\n");
    check(window.runDemoReplay(base, csv), "Unsupported CSV not checked in worker");
    finishPreview(window);
    check(window.statusBar()->currentMessage().contains("cut=1") && window.displayedMeshCount() == 1 &&
              window.spatialCameraMatrix() == camera,
          "Rejected CSV changed preview/camera");
    check(window.findChild<QAction*>("actionRunLegacyPlacementCsv"), "Mixed placement menu missing");
    check(window.runDemoReplay(base, csv, GALegacyPoseReplayMode::Placements), "Non-cut legacy placement rejected");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.publishedPoseCount() == 1 &&
              window.displayedMeshCount() == 1,
          "Non-cut placement cut stock or failed publication");
    const auto moveReplay = root + "/move.gademo";
    check(window.exportDemoReplay(moveReplay), "Non-cut replay export failed");
    QFile moveFile(moveReplay);
    check(moveFile.open(QIODevice::ReadOnly), "Non-cut replay missing");
    check(moveFile.readAll().startsWith("GA_CUTTING_DEMO 2\n"), "Non-cut export lost version");
    check(window.runDemoReplay(moveReplay), "Non-cut standalone replay rejected");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.displayedMeshCount() == 1, "Non-cut roundtrip cut stock");
    fixture(csv, "id,tx,ty,tz,qx,qy,qz,qw,cut,sweep\n0,4,0,0,0,0,0,1,0,0\n1,0.25,0,0,0,0,0,1,1,1\n");
    auto* motion = window.findChild<QAction*>("actionRunLegacyMotionCsv");
    auto* edit = window.findChild<QMenu*>("menuEdit");
    check(motion && edit && edit->actions().contains(motion), "Motion CSV entry missing from Edit menu");
    const auto selectInput = [](const QString& path, const QString& filter)
    {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return false;
        if (dialog->acceptMode() != QFileDialog::AcceptOpen || !dialog->selectedNameFilter().contains(filter))
        {
            dialog->reject();
            return false;
        }
        dialog->selectFile(path);
        QMetaObject::invokeMethod(dialog, "accept");
        if (!dialog->isVisible())
            return true;
        dialog->reject();
        return false;
    };
    bool csvSelected = false;
    QTimer::singleShot(0, &window, [&]
    {
        if (selectInput(base, "*.gademo"))
            QTimer::singleShot(0, &window, [&] { csvSelected = selectInput(csv, "*.csv"); });
    });
    motion->trigger();
    check(csvSelected && window.spatialPreviewPending(), "Legacy motion dialogs did not start background replay");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.publishedPoseCount() == 2, "Legacy motion replay failed");
    const auto sweepReplay = root + "/sweep.gademo";
    check(window.exportDemoReplay(sweepReplay), "Cannot save accepted CSV sweep");
    QFile sweepFile(sweepReplay);
    check(sweepFile.open(QIODevice::ReadOnly), "Missing standalone motion replay");
    const auto swept = gaReadDemoReplay(sweepFile.readAll().toStdString());
    check(swept.metadata.scenario == "legacy_motion_csv" && swept.motion.operations.size() == 2 &&
              !swept.motion.operations[0].cut && swept.motion.operations[1].translationEndpoints &&
              swept.motion.operations[1].translationEndpoints->from.x == 4 &&
              swept.motion.operations[1].translationEndpoints->to.x == .25, "Menu replay lost CSV sweep endpoints");
    check(QFile::remove(csv), "Cannot remove CSV fixture");
    check(window.runDemoReplay(sweepReplay), "Standalone sweep still needs CSV");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.publishedPoseCount() == 2, "Standalone sweep failed");
    check(window.runDemoReplay(converted), "Converted replay still needs legacy CSV");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.publishedPoseCount() == 1, "Converted replay failed");
}

void checkJogInput()
{
    QObject owner, viewport, native;
    bool ready = true;
    std::vector<ga::coordinates::Vector3> accepted;
    GAQtSpatialJogInput input(
        &owner, &viewport, &native,
        [&]
        {
            return ready;
        },
        [&](auto offset)
        {
            accepted.push_back(offset);
            ready = false;
            return true;
        });
    const auto key = [&](QEvent::Type type, int code, bool repeat = false)
    {
        QKeyEvent event(type, code, Qt::NoModifier, {}, repeat);
        QApplication::sendEvent(&native, &event);
    };
    const auto cycle = [&]
    {
        QEventLoop loop;
        QTimer::singleShot(GAQtSpatialJogInput::DefaultIntervalMs * 3, &loop, &QEventLoop::quit);
        loop.exec();
    };
    check(input.enable(.25), "Input enable");
    key(QEvent::KeyPress, Qt::Key_D);
    check(accepted.size() == 1 && accepted[0].x == .25, "Initial key step");
    for (int i = 0; i < 20; ++i)
    {
        key(QEvent::KeyRelease, Qt::Key_D, true);
        key(QEvent::KeyPress, Qt::Key_D, true);
    }
    cycle();
    check(accepted.size() == 1, "Busy OS repeats queued commands");
    ready = true;
    cycle();
    check(accepted.size() == 2, "Held key did not resume after settlement");
    key(QEvent::KeyRelease, Qt::Key_D);
    ready = true;
    cycle();
    check(accepted.size() == 2, "Released key continued moving");
    key(QEvent::KeyPress, Qt::Key_W);
    QFocusEvent focus(QEvent::FocusOut);
    QApplication::sendEvent(&native, &focus);
    ready = true;
    cycle();
    check(accepted.size() == 3 && accepted.back().y == .25, "Focus loss retained motion keys");
    input.disable();
    key(QEvent::KeyPress, Qt::Key_Q);
    cycle();
    check(accepted.size() == 3, "Disabled input accepted motion");
    check(!input.enable(0), "Zero step enabled");
    const auto stats = input.statistics();
    check(stats.presses == 22 && stats.releases == 21 && stats.ignoredAutoRepeats == 40 && stats.acceptedSteps == 3 &&
              stats.rejectedSteps == 0 && stats.busyAdvances > 0 && stats.focusResets == 1,
          "Input counters conflate repeats, busy attempts or submissions");
    const auto report = QJsonDocument::fromJson(input.reportJson()).object();
    check(report.value("event_queue_ms").isNull() && report.value("input_to_photon_ms").isNull() &&
              !report.value("enabled").toBool() && report.value("has_recording").toBool(),
          "Input report fabricates latency or loses recording on disable");
    check(input.enable(.25) && input.statistics().acceptedSteps == 0, "New binding did not reset diagnostics");
    key(QEvent::KeyPress, Qt::Key_D);
    QKeyEvent modified(QEvent::KeyPress, Qt::Key_W, Qt::ControlModifier);
    QApplication::sendEvent(&native, &modified);
    ready = true;
    cycle();
    check(accepted.size() == 4 && input.statistics().modifierResets == 1, "Modified shortcut reset");
    input.disable();
    GAQtSpatialJogInput rejectedInput(
        &owner, &viewport, &native,
        []
        {
            return true;
        },
        [](auto)
        {
            return false;
        });
    check(rejectedInput.enable(.25), "Rejected input fixture");
    key(QEvent::KeyPress, Qt::Key_D);
    check(!rejectedInput.enabled() && rejectedInput.statistics().rejectedSteps == 1 &&
              rejectedInput.statistics().acceptedSteps == 0,
          "Rejected submission counted as accepted");
}
void checkKeyboardCut(const QString& plugin, const QString& root, bool nativeWindow = false)
{
    geomart::GeometryArtistMain window;
    check(window.initializeFileImport(plugin), "Keyboard plugin");
    const auto inputReport = root + "/keyboard-input.json";
    check(!window.exportKeyboardInputReport(inputReport) && !QFile::exists(inputReport), "Export before first binding");
    const auto stock = root + "/keyboard-stock.off", cutter = root + "/keyboard-cutter.off";
    fixture(stock, cubeOff(0, 2));
    fixture(cutter, cubeOff(0, 1));
    check(window.importFile(stock).status == GAFileStatus::Success && window.previewSelectedMesh(), "Keyboard stock");
    finishPreview(window);
    check(window.subdividePreview(1), "Keyboard partition");
    finishPreview(window);
    check(window.importFile(cutter).status == GAFileStatus::Success, "Keyboard cutter");
    if (nativeWindow)
        window.show();
    auto* viewport = window.findChild<QWidget*>("spatialPreviewViewport");
    check(viewport, "Missing preview viewport");
    viewport->setFocus();
    QCoreApplication::processEvents();
    QObject* target = viewport;
    if (nativeWindow)
        for (auto* native : QGuiApplication::allWindows())
            if (native->objectName() == "spatialPreviewRenderWindow" && window.windowHandle()->isAncestorOf(native))
                target = native;
    check(!nativeWindow || target != viewport, "Native preview window missing");
    const auto key = [&](QEvent::Type type, bool repeat = false)
    {
        QKeyEvent event(type, Qt::Key_D, Qt::NoModifier, {}, repeat);
        QApplication::sendEvent(target, &event);
    };
    auto* action = window.findChild<QAction*>("actionKeyboardCut");
    check(action, "Missing keyboard cutting action");
    QTimer::singleShot(0, &window, [&]
    {
        auto* dialog = window.findChild<QDialog*>("keyboardCutDialog");
        if (!dialog)
            return;
        if (auto* step = dialog->findChild<QDoubleSpinBox*>("keyboardCutStep"))
            step->setValue(.5);
        dialog->accept();
    });
    action->trigger();
    check(window.keyboardCutEnabled() && action->isChecked(), "Keyboard entry");
    const auto camera = window.spatialCameraMatrix();
    key(QEvent::KeyPress);
    key(QEvent::KeyPress, true);
    key(QEvent::KeyRelease);
    check(window.spatialPreviewPending() && window.spatialJogPosition().value()[0] == 0, "Key did not submit privately");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.spatialJogPosition().value()[0] == .5 &&
              window.displayedMeshCount() == 7,
          "First keyboard sweep failed");
    key(QEvent::KeyPress);
    key(QEvent::KeyRelease);
    finishPreview(window);
    check(window.spatialJogPosition().value()[0] == 1 && window.displayedMeshCount() == 6 &&
              window.spatialCameraMatrix() == camera,
          "Second keyboard sweep failed or moved camera");
    auto* reportAction = window.findChild<QAction*>("actionExportKeyboardInputReport");
    auto* fileMenu = window.findChild<QMenu*>("menuFile");
    check(reportAction && fileMenu && fileMenu->actions().contains(reportAction), "Missing keyboard report action");
    QTimer::singleShot(0, &window, [&]
    {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        dialog->selectFile(root + "/keyboard-input");
        QMetaObject::invokeMethod(dialog, "accept");
        if (dialog->isVisible())
            dialog->reject();
    });
    reportAction->trigger();
    QFile inputFile(inputReport);
    check(inputFile.open(QIODevice::ReadOnly), "Keyboard report missing");
    const auto inputJson = QJsonDocument::fromJson(inputFile.readAll()).object();
    check(inputJson.value("schema_version").toInt() == 1 && inputJson.value("kind") == "keyboard_input_counters" &&
              inputJson.value("counters").toObject().value("accepted_steps").toInteger() == 2 &&
              inputJson.value("counters").toObject().value("ignored_auto_repeat_events").toInteger() == 1 &&
              inputJson.value("event_queue_ms").isNull(),
          "Keyboard window report disagrees with submitted input");
    check(!window.exportKeyboardInputReport(root + "/input-report.md"), "Wrong input report extension accepted");
    key(QEvent::KeyPress);
    const auto pendingPath = root + "/pending.json";
    check(window.spatialPreviewPending() && window.exportKeyboardInputReport(pendingPath), "Export during a pending cut");
    QFile pendingFile(pendingPath);
    check(pendingFile.open(QIODevice::ReadOnly) &&
              QJsonDocument::fromJson(pendingFile.readAll()).object().value("counters").toObject()
                      .value("accepted_steps").toInteger() == 3,
          "Pending submission missing from input statistics");
    window.findChild<QAction*>("actionReset")->trigger();
    key(QEvent::KeyRelease);
    finishPreview(window);
    check(!window.keyboardCutEnabled() && window.spatialJogPosition().value()[0] == 1,
          "Stop did not cancel unpublished jog");
    check(window.setKeyboardCutEnabled(true, .5), "Keyboard rebind");
    check(window.subdividePreview(1), "External operation while armed");
    finishPreview(window);
    QCoreApplication::processEvents(); // A no-op subdivision may settle before its queued wakeup.
    check(!window.keyboardCutEnabled() && !window.spatialJogPosition(), "External operation left stale binding armed");
}

QByteArray readDemoFile(const QString& path)
{
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "Cannot read demo report");
    return file.readAll();
}

void selectDemoReplayFile(QAction* action, const QMenu* menu, const QString& path, QFileDialog::AcceptMode mode)
{
    check(action && menu && menu->actions().contains(action), "Replay action missing from its menu");
    bool selected = false;
    QObject scope;
    QTimer::singleShot(0, &scope, [&]
    {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        if (dialog->acceptMode() != mode || !dialog->selectedNameFilter().contains("*.gademo") ||
            (mode == QFileDialog::AcceptSave && dialog->defaultSuffix() != "gademo"))
        {
            dialog->reject();
            return;
        }
        dialog->selectFile(path);
        selected = QMetaObject::invokeMethod(dialog, "accept");
        if (dialog->isVisible())
            dialog->reject();
    });
    action->trigger();
    check(selected, "Replay file dialog did not accept the selection");
}

void checkDemoReport(const QString& directory)
{
    geomart::GeometryArtistMain window;
    auto* action = window.findChild<QAction*>("actionExportDemoReport");
    auto* fileMenu = window.findChild<QMenu*>("menuFile");
    auto* stop = window.findChild<QAction*>("actionReset");
    check(action && fileMenu && fileMenu->actions().contains(action) && stop, "Missing demo report controls");
    const auto path = directory + QString::fromUtf8("/\u603b\u62a5\u544a.json");
    fixture(path, "keep");
    check(!window.exportDemoReport(path) && readDemoFile(path) == "keep", "Idle export replaced file");
    check(window.runRandomDemo({.seed = 123, .poses = 2}), "Random demo rejected");
    check(!window.exportDemoReport(path) && readDemoFile(path) == "keep", "Busy export replaced file");
    finishPreview(window);
    const auto replay = directory + "/random.gademo";
    selectDemoReplayFile(window.findChild<QAction*>("actionExportDemoReplay"), fileMenu,
                         directory + "/random", QFileDialog::AcceptSave);
    const auto randomInput = gaReadDemoReplay(readDemoFile(replay).toStdString());
    check(randomInput.metadata.scenario == "random" && randomInput.motion.waypoints.size() == 2,
          "Non-random input exported");
    selectDemoReplayFile(window.findChild<QAction*>("actionReplayDemo"), window.findChild<QMenu*>("menuEdit"),
                         replay, QFileDialog::AcceptOpen);
    check(window.spatialPreviewPending() && !window.runDemoReplay(replay), "Generic replay or busy guard failed");
    finishPreview(window);
    check(window.publishedPoseCount() == 2, "Saved random input failed to replay");
    check(!window.runSphereDemo(0, 0) && window.exportDemoReport(path), "Rejected demo changed report selection");
    const auto json = QJsonDocument::fromJson(readDemoFile(path)).object();
    check(json.value("kind") == "cutting_demo" && json.value("schema_version").toInt() == 1 &&
              json.value("scenario") == "random" && json.value("status") == "completed" &&
              json.value("parameters").toObject().value("seed").toInt() == 123 &&
              json.value("phase_wall_ms").toObject().value("planning").isNull() &&
              json.value("pose_report").toObject().value("published").toInt() == 2,
          "Random JSON lost the selected run or nested cuts");
    const auto unsupported = directory + "/demo.txt";
    fixture(unsupported, "keep");
    check(!window.exportDemoReport(unsupported) && readDemoFile(unsupported) == "keep", "Unsupported extension replaced file");

    bool choseMarkdown = false;
    QTimer::singleShot(0, &window, [&]
    {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto* name = dialog->findChild<QLineEdit*>("fileNameEdit");
        const auto filters = dialog->nameFilters().filter("*.md");
        if (!name || filters.size() != 1)
        {
            dialog->reject();
            return;
        }
        dialog->selectNameFilter(filters.front());
        // Programmatic filter selection does not emit the user's filterSelected signal.
        dialog->filterSelected(filters.front());
        choseMarkdown = dialog->defaultSuffix() == "md";
        dialog->setDirectory(directory);
        name->setText("demo-summary");
        QMetaObject::invokeMethod(dialog, "accept");
    });
    action->trigger();
    check(choseMarkdown, "Markdown filter did not set the file suffix");
    const auto markdown = readDemoFile(directory + "/demo-summary.md");
    check(markdown.startsWith("# Demo summary") && markdown.contains("| cutting_and_display |") &&
              markdown.contains("\"scenario\": \"random\""), "File menu did not write the Markdown report");

    const auto broken = directory + "/broken.gademo";
    fixture(broken, "broken");
    check(window.runDemoReplay(broken), "File request failed before reaching the worker");
    finishPreview(window);
    check(window.publishedPoseCount() == 2 && !window.exportDemoReplay(broken) && readDemoFile(broken) == "broken",
          "Failed replay changed the preview or allowed stale export");
    check(window.exportDemoReport(path) && QJsonDocument::fromJson(readDemoFile(path)).object().value("status") == "failed",
          "Asynchronous replay failure was not reported");
    check(window.runDemoReplay(replay), "Replay restart rejected");
    stop->trigger();
    finishPreview(window);
    check(window.publishedPoseCount() == 2 && !window.exportDemoReplay(broken), "Stopped replay published input");

    check(window.runSphereDemo(1, 0), "Sphere setup rejected");
    stop->trigger();
    finishPreview(window);
    check(window.exportDemoReport(path), "Cancelled Sphere report unavailable");
    check(window.exportDemoReplay(replay), "Cancelled Sphere lost its complete input");
    const auto sphereInput = gaReadDemoReplay(readDemoFile(replay).toStdString());
    check(sphereInput.metadata.scenario == "sphere" && sphereInput.motion.waypoints.size() == 32,
          "Wrong Sphere snapshot");
    const auto sphere = QJsonDocument::fromJson(readDemoFile(path)).object();
    check(sphere.value("scenario") == "sphere" && sphere.value("status") == "cancelled" &&
              sphere.value("pose_report").isNull(), "Cancelled setup borrowed the preceding random cuts");
}

void checkNonCuttingPlacement(const QString& plugin, const QString& root)
{
    geomart::GeometryArtistMain window;
    check(window.initializeFileImport(plugin), "Placement plugin");
    const auto stock = root + "/position-stock.off", operand = root + "/position-source.off";
    fixture(stock, cubeOff(0, 2));
    fixture(operand, cubeOff(3, 4));
    check(window.importFile(stock).status == GAFileStatus::Success && window.previewSelectedMesh(), "Position stock");
    finishPreview(window);
    check(window.subdividePreview(1), "Position partition");
    finishPreview(window);
    check(window.importFile(operand).status == GAFileStatus::Success, "Position operand import");
    auto* action = window.findChild<QAction*>("actionPositionSelectedOperand");
    auto* reposition = window.findChild<QAction*>("actionRepositionOperand");
    check(action && reposition, "Placement menu missing");
    bool dialogSeen = false;
    QTimer::singleShot(0,
                       [&]
                       {
                           auto* dialog = window.findChild<QDialog*>("spatialPlacementDialog");
                           if (!dialog)
                               return;
                           dialogSeen = true;
                           for (const auto* name : {"poseTranslationX", "poseTranslationY", "poseTranslationZ"})
                               dialog->findChild<QDoubleSpinBox*>(name)->setValue(-3);
                           dialog->findChild<QDoubleSpinBox*>("poseAngle")->setValue(90);
                           dialog->accept();
                       });
    const auto camera = window.spatialCameraMatrix();
    action->trigger();
    check(dialogSeen && window.spatialPreviewPending() && !window.placeSelectedOperand({}, true), "Placement dialog/busy");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.displayedMeshCount() == 8 && window.spatialOperandModel() &&
              std::abs((*window.spatialOperandModel())[12] + 3) < 1e-5 &&
              std::abs((*window.spatialOperandModel())[1] - 1) < 1e-5 && window.spatialCameraMatrix() == camera,
          "Placement changed stock or camera");
    window.findChild<QListWidget*>("importedMeshList")->setCurrentRow(0);
    QTimer::singleShot(0, &window, [&]
    {
        auto* dialog = window.findChild<QDialog*>("spatialPlacementDialog");
        if (dialog)
        {
            dialog->findChild<QDoubleSpinBox*>("poseTranslationX")->setValue(2);
            dialog->accept();
        }
    });
    reposition->trigger();
    finishPreview(window);
    const auto moved = window.spatialOperandModel();
    check(moved && (*moved)[12] == 2 && (*moved)[0] == 1 && window.displayedMeshCount() == 8 &&
              window.spatialCameraMatrix() == camera && window.artifactCount() == 2,
          "Reposition must be absolute and preserve stock and camera");
    check(window.placeSelectedOperand({}, true), "Cancel reposition fixture");
    window.findChild<QAction*>("actionReset")->trigger();
    finishPreview(window);
    check(window.spatialOperandModel() == moved, "Cancelled placement changed the preview");

    GASpatialPlacementSettings atStock;
    atStock.translation = {-3, -3, -3};
    check(window.placeSelectedOperand(atStock, true), "Move held cutter into stock");
    finishPreview(window);
    const auto cutPose = window.spatialOperandModel();
    auto* cut = window.findChild<QAction*>("actionSubtractPositionedOperand");
    check(cut && window.findChild<QMenu*>("menuEdit")->actions().contains(cut), "Positioned cut menu missing");
    cut->trigger();
    check(window.spatialPreviewPending() && !window.subtractPositionedOperand(), "Duplicate positioned cut accepted");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.displayedMeshCount() == 7 &&
              window.spatialOperandModel() == cutPose && window.artifactCount() == 2,
          "Cut at current pose used the selected stock or lost the positioned operand");
}

void checkHelicalEntry(const QString& plugin, const QString& root)
{
    geomart::GeometryArtistMain window;
    check(window.initializeFileImport(plugin), "Helix plugin");
    const auto stock = root + "/helix-stock.off";
    fixture(stock, cubeOff(-1, 1));
    check(window.importFile(stock).status == GAFileStatus::Success && window.previewSelectedMesh(), "Helix stock");
    finishPreview(window);
    const auto initialCamera = window.spatialCameraMatrix();
    auto* action = window.findChild<QAction*>("actionGenerateHelicalMesh");
    check(action, "Helix menu missing");
    bool opened = false, rejectedBadInput = false;
    QTimer::singleShot(0, &window,
                       [&]
                       {
                           auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                           opened = dialog && dialog->objectName() == "helicalMeshDialog";
                           if (!opened)
                               return;
                           auto* profile = dialog->findChild<QPlainTextEdit*>("helixProfile");
                           auto* generate = dialog->findChild<QPushButton*>("helixGenerate");
                           profile->setPlainText("nan,0\n0,1\n1,0");
                           generate->click();
                           rejectedBadInput = !dialog->findChild<QLabel*>("helixInputError")->text().isEmpty();
                           profile->setPlainText("radial,axial\n0,-0.03\n0.05,0\n0,0.03");
                           dialog->findChild<QDoubleSpinBox*>("helixTurns")->setValue(.5);
                           dialog->findChild<QSpinBox*>("helixSamples")->setValue(16);
                           dialog->findChild<QDoubleSpinBox*>("helixChord")->setValue(0);
                           generate->click();
                       });
    action->trigger();
    check(opened && rejectedBadInput && window.spatialPreviewPending(), "Helix dialog/validation did not start");
    check(!window.subdividePreview() && !window.runSphereDemo() && !window.exportSpatialMesh(root + "/busy-helix.off"),
          "Concurrent helical mutation accepted");
    finishPreview(window);
    check(window.helicalMeshError().isEmpty() && window.artifactCount() == 2 && window.dataObjectCount() == 2 &&
              window.displayedMeshCount() == 1 && window.spatialCameraMatrix() == initialCamera,
          "Helix did not publish neutral data or replaced stock");
    check(window.subtractSelectedMesh(), "Generated mesh cannot be used as an operand");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty(), "Generated operand difference failed");
    const auto operandModel = window.spatialOperandModel();
    check(operandModel.has_value() && (*operandModel)[0] == 1 && (*operandModel)[12] == 0,
          "Static operand overlay missing");
    auto* showOperand = window.findChild<QAction*>("actionShowSpatialOperand");
    check(showOperand && showOperand->isChecked(), "Operand view toggle missing");
    const auto camera = window.spatialCameraMatrix();
    const auto meshCount = window.displayedMeshCount();
    showOperand->setChecked(false);
    check(!window.spatialOperandModel() && !window.spatialPreviewPending() &&
              window.displayedMeshCount() == meshCount && window.spatialCameraMatrix() == camera,
          "Visibility toggle modified geometry or camera");
    showOperand->setChecked(true);
    check(window.spatialOperandModel() == operandModel, "Visibility toggle discarded operand mesh");
    GAHelicalMeshRequest request;
    request.profile = {{0, -.03}, {.05, 0}, {0, .03}};
    request.parameters.radius = .35;
    request.parameters.lead = .2;
    request.parameters.turns = .5;
    request.parameters.segmentsPerTurn = 16;
    request.parameters.maxRailChordError = 0;
    check(window.generateHelicalMesh(request), "Cancel helix start");
    window.findChild<QAction*>("actionReset")->trigger();
    finishPreview(window);
    check(window.artifactCount() == 2 && window.dataObjectCount() == 2, "Cancelled helix published data");
    request.profile.clear();
    check(window.generateHelicalMesh(request), "Invalid helix not accepted for background validation");
    finishPreview(window);
    check(!window.helicalMeshError().isEmpty() && window.artifactCount() == 2, "Failed helix published data");
    // Generation is independent of the file plugin.
    geomart::GeometryArtistMain independent;
    check(!independent.initializeFileImport(root + "/absent-plugin"), "Missing plugin fixture");
    request.profile = {{0, -.03}, {.05, 0}, {0, .03}};
    check(independent.generateHelicalMesh(request), "Plugin-free generation rejected");
    finishPreview(independent);
    check(independent.helicalMeshError().isEmpty() && independent.artifactCount() == 1 &&
              independent.previewSelectedMesh(),
          "Plugin-free generated mesh unavailable");
    finishPreview(independent);
}
bool setSelfIntersectionLimit(QDialog& dialog, int limit)
{
    auto* toggle = dialog.findChild<QCheckBox*>("repairSelfIntersections");
    auto* iterations = dialog.findChild<QSpinBox*>("repairSelfIntersectionIterations");
    if (!toggle || !iterations || toggle->isChecked() || iterations->isEnabled() ||
        iterations->value() != GAMeshInputRepairOptions::DefaultSelfIntersectionIterations ||
        iterations->minimum() != 1 || iterations->maximum() != GAMeshInputRepairOptions::MaximumSelfIntersectionIterations)
        return false;
    toggle->setChecked(true);
    iterations->setValue(limit);
    return iterations->isEnabled() && iterations->value() == limit;
}
void saveOffFromMenu(geomart::GeometryArtistMain& window, const char* actionName, const QString& output,
                     bool requestRepair = false)
{
    auto* action = window.findChild<QAction*>(actionName);
    auto* menu = window.findChild<QMenu*>("menuFile");
    check(action && menu && menu->actions().contains(action), "File menu OFF export entry missing");
    bool selected = false;
    const auto chooseFile = [&]
    {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        if (dialog->acceptMode() != QFileDialog::AcceptSave || dialog->defaultSuffix() != "off" ||
            !dialog->selectedNameFilter().contains("*.off"))
        {
            dialog->reject();
            return;
        }
        dialog->selectFile(output.chopped(4));
        selected = QMetaObject::invokeMethod(dialog, "accept");
        if (dialog->isVisible())
            dialog->reject();
    };
    if (requestRepair)
    {
        QTimer::singleShot(0, &window, [&]
        {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto* planar = dialog->findChild<QCheckBox*>("repairPlanar");
            auto* stitch = dialog->findChild<QCheckBox*>("repairStitch");
            if (!planar || !stitch || planar->isChecked() || stitch->isChecked() || !setSelfIntersectionLimit(*dialog, 3))
            {
                dialog->reject();
                return;
            }
            planar->setChecked(true);
            stitch->setChecked(true);
            dialog->accept();
            QTimer::singleShot(0, &window, chooseFile);
        });
    }
    else
        QTimer::singleShot(0, &window, chooseFile);
    action->trigger();
    check(selected && window.spatialPreviewPending() && !window.subtractPositionedOperand(),
          "OFF file dialog or background export failed");
}
void checkPositionedExport(const QString& plugin, const QString& root)
{
    geomart::GeometryArtistMain window;
    check(window.initializeFileImport(plugin), "Operand export plugin");
    const auto output = root + QString::fromUtf8("/\u5200\u5177 positioned.off");
    check(!window.exportPositionedOperand(output), "Export accepted without an operand");
    const auto stock = root + "/operand-export-stock.off", source = root + "/operand-export-source.off";
    fixture(stock, cubeOff(0, 2));
    fixture(source, cubeOff(2, 3));
    check(window.importFile(stock).status == GAFileStatus::Success && window.previewSelectedMesh(), "Load stock");
    finishPreview(window);
    check(window.importFile(source).status == GAFileStatus::Success, "Import export operand");
    GASpatialPlacementSettings pose;
    pose.translation = {-2, -2, -2};
    check(window.placeSelectedOperand(pose), "Place cutter in stock");
    finishPreview(window);
    const auto publishedPath = root + "/last-cut.off";
    check(!window.exportSpatialOperand(publishedPath), "Free placement became a published cut");
    check(window.subtractPositionedOperand() && !window.exportSpatialOperand(publishedPath), "Cut at previous pose");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty(), "Previous cut failed");

    window.findChild<QListWidget*>("importedMeshList")->setCurrentRow(0);
    window.findChild<QAction*>("actionShowSpatialOperand")->setChecked(false);
    constexpr double X = 16'777'216.25;
    pose.translation = {X, 10, -5};
    pose.rotationRadians = std::numbers::pi / 2;
    check(window.placeSelectedOperand(pose, true) && !window.exportPositionedOperand(output),
          "Operand export accepted before repositioning finished");
    finishPreview(window);
    const auto camera = window.spatialCameraMatrix();
    const auto bodies = window.displayedMeshCount();
    saveOffFromMenu(window, "actionExportPositionedOperand", output);
    finishPreview(window);
    check(window.spatialMeshExportError().isEmpty() && window.spatialCameraMatrix() == camera &&
              window.displayedMeshCount() == bodies && window.artifactCount() == 2 && window.dataObjectCount() == 2,
          "Export changed the preview or live document");
    QFile file(output);
    check(file.open(QIODevice::ReadOnly), "Positioned OFF file missing");
    const auto bytes = file.readAll();
    file.close();
    std::istringstream off(bytes.toStdString());
    std::string magic;
    unsigned vertices, faces, edges;
    check((off >> magic >> vertices >> faces >> edges) && magic == "OFF" && vertices == 8 && faces == 12,
          "Wrong positioned OFF mesh");
    unsigned corners = 0;
    for (unsigned i = 0; i < vertices; ++i)
    {
        double x, y, z;
        check(bool(off >> x >> y >> z), "Missing operand vertex");
        const auto side = [](double value, double low)
        {
            if (std::abs(value - low) < 1e-7)
                return 0;
            if (std::abs(value - (low + 1)) < 1e-7)
                return 1;
            throw std::runtime_error("OFF vertex does not match current native pose");
        };
        const auto corner = side(x, X - 3) + 2 * side(y, 12) + 4 * side(z, -3);
        corners |= 1u << corner;
    }
    check(corners == 0xff, "Positioned OFF lost cube corners");
    check(!window.exportPositionedOperand(output + ".obj"), "Unsupported operand suffix accepted");

    // The selected stock becomes a different positioned operand, while the cut still refers to the unit tool.
    check(window.placeSelectedOperand(pose), "Select a different source for free placement");
    finishPreview(window);
    saveOffFromMenu(window, "actionExportSpatialOperand", publishedPath);
    finishPreview(window);
    check(window.spatialMeshExportError().isEmpty() && window.spatialCameraMatrix() == camera &&
              window.displayedMeshCount() == bodies && window.dataObjectCount() == 2 && window.artifactCount() == 2,
          "Published operand export changed the preview");
    QFile publishedFile(publishedPath);
    check(publishedFile.open(QIODevice::ReadOnly), "Published operand OFF missing");
    const auto publishedBytes = publishedFile.readAll();
    std::istringstream published(publishedBytes.toStdString());
    check((published >> magic >> vertices >> faces >> edges) && magic == "OFF" && vertices == 8 && faces == 12,
          "Published OFF topology wrong");
    corners = 0;
    for (unsigned i = 0; i < vertices; ++i)
    {
        double x, y, z;
        check((published >> x >> y >> z) && (x == 0 || x == 1) && (y == 0 || y == 1) && (z == 0 || z == 1),
              "Published OFF used the active operand or its new pose");
        corners |= 1u << static_cast<unsigned>(x + 2 * y + 4 * z);
    }
    check(corners == 0xff, "Last cut OFF lost corners");
    pose.translation = {1e20, 0, 0};
    pose.rotationRadians = 0;
    check(window.placeSelectedOperand(pose, true), "Collapsed export fixture");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.exportPositionedOperand(output), "Precision failure fixture");
    finishPreview(window);
    check(!window.spatialMeshExportError().isEmpty() && file.open(QIODevice::ReadOnly) && file.readAll() == bytes,
          "Collapsed OFF coordinates replaced the previous export");
}
void checkRepairEntry(const QString& plugin, const QString& root)
{
    geomart::GeometryArtistMain window;
    check(window.initializeFileImport(plugin), "Repair plugin");
    check(!window.repairSelectedMesh({}), "Repair accepted without a selected mesh");
    const auto stock = root + "/repair-stock.off", open = root + "/repair-open.off";
    fixture(stock, cubeOff(0, 2));
    auto lines = cubeOff(0, 1).split('\n');
    lines[1] = "8 10 0";
    lines.removeAt(10);
    lines.removeAt(10);
    fixture(open, lines.join('\n'));
    check(window.importFile(stock).status == GAFileStatus::Success && window.previewSelectedMesh(), "Repair stock");
    finishPreview(window);
    check(window.subdividePreview(1), "Partition repair stock");
    finishPreview(window);
    check(window.displayedMeshCount() == 8, "Missing stock partitions");
    check(window.importFile(open).status == GAFileStatus::Success, "Open repair source import");

    check(window.repairSelectedMesh({}), "Default repair not accepted");
    check(!window.subdividePreview() && !window.exportSpatialMesh(root + "/busy-repair.off") &&
              window.importFile(stock).status != GAFileStatus::Success,
          "Repair did not reserve application mutation");
    finishPreview(window);
    check(!window.meshRepairError().isEmpty() && window.artifactCount() == 2 && window.displayedMeshCount() == 8,
          "Failed repair published data or damaged stock");
    auto* action = window.findChild<QAction*>("actionRepairSelectedMesh");
    auto* menu = window.findChild<QMenu*>("menuEdit");
    check(action && menu && menu->actions().contains(action), "Repair menu missing");
    auto* list = window.findChild<QListWidget*>("importedMeshList");
    const auto sourceId = list->currentItem()->data(Qt::UserRole);
    QTimer::singleShot(0, &window, [&]
    {
        if (auto* dialog = window.findChild<QDialog*>("meshRepairDialog"))
            dialog->reject();
    });
    action->trigger();
    check(!window.spatialPreviewPending() && list->count() == 2, "Dismissed repair dialog submitted work");
    bool opened = false;
    QTimer::singleShot(0, &window,
                       [&]
                       {
                           if (auto* dialog = window.findChild<QDialog*>("meshRepairDialog"))
                           {
                               auto* fill = dialog->findChild<QCheckBox*>("repairFillHoles");
                               auto* planar = dialog->findChild<QCheckBox*>("repairPlanar");
                               auto* split = dialog->findChild<QCheckBox*>("repairSplit");
                               auto* stitch = dialog->findChild<QCheckBox*>("repairStitch");
                               opened = dialog->windowTitle() == "Repair selected mesh" && fill && !fill->isChecked() &&
                                        planar && !planar->isChecked() && split && !split->isChecked() &&
                                        stitch && !stitch->isChecked();
                               if (!opened)
                               {
                                   dialog->reject();
                                   return;
                               }
                               planar->setChecked(true);
                               fill->setChecked(true);
                               dialog->findChild<QSpinBox*>("repairHoleEdges")->setValue(4);
                               dialog->accept();
                           }
                       });
    action->trigger();
    check(opened && window.spatialPreviewPending(), "Repair dialog or defaults failed");
    list->setCurrentRow(0); // The worker already holds the chosen source.
    finishPreview(window);
    check(window.meshRepairError().isEmpty() && window.artifactCount() == 3 && window.dataObjectCount() == 3 &&
              window.displayedMeshCount() == 8,
          "Repaired mesh not independently published");
    check(list->count() == 3 && list->currentRow() == 2 && list->item(1)->data(Qt::UserRole) == sourceId &&
              list->currentItem()->data(Qt::UserRole) != sourceId, "Repair did not select a separate artifact");
    check(window.previewSelectedMesh(), "Repaired artifact cannot preview");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty(), "Repaired artifact is not a valid solid");
    list->setCurrentRow(1);
    check(window.previewSelectedMesh(), "Original open mesh preview fixture");
    finishPreview(window);
    check(!window.spatialPreviewError().isEmpty(), "Repair modified original open mesh");
    GAMeshInputRepairOptions options;
    options.fillHoles = true;
    check(window.repairSelectedMesh(options), "Cancel repair start");
    window.findChild<QAction*>("actionReset")->trigger();
    finishPreview(window);
    check(window.artifactCount() == 3 && window.dataObjectCount() == 3, "Cancelled repair published data");
}
void checkSelfIntersectionRepair(const QString& plugin, const QString& root)
{
    geomart::GeometryArtistMain window;
    check(window.initializeFileImport(plugin), "Self-intersection fixture plugin");
    const auto path = root + "/folded-cube.off";
    const auto source = ga::cgal_test::penetratedCube();
    const auto view = source->view();
    std::ostringstream off;
    off << "OFF\n" << view.vertexCount << ' ' << view.indexCount / 3 << " 0\n";
    for (std::size_t i = 0; i < view.vertexCount; ++i)
        off << view.positions[3 * i] << ' ' << view.positions[3 * i + 1] << ' ' << view.positions[3 * i + 2] << '\n';
    for (std::size_t i = 0; i < view.indexCount; i += 3)
        off << "3 " << view.indices[i] << ' ' << view.indices[i + 1] << ' ' << view.indices[i + 2] << '\n';
    fixture(path, QByteArray::fromStdString(off.str()));
    check(window.importFile(path).status == GAFileStatus::Success, "Import folded mesh");
    check(window.repairSelectedMesh({}), "Submit default repair");
    finishPreview(window);
    check(!window.meshRepairError().isEmpty() && window.artifactCount() == 1, "Default repair rebuilt the surface");
    auto* action = window.findChild<QAction*>("actionRepairSelectedMesh");
    check(action, "Repair action missing");
    for (int limit : {1, static_cast<int>(GAMeshInputRepairOptions::DefaultSelfIntersectionIterations)})
    {
        bool selected = false;
        QTimer::singleShot(0, &window, [&]
        {
            if (auto* dialog = window.findChild<QDialog*>("meshRepairDialog"))
            {
                selected = setSelfIntersectionLimit(*dialog, limit);
                dialog->accept();
            }
        });
        action->trigger();
        check(selected && window.spatialPreviewPending(), "Repair iteration control unavailable");
        finishPreview(window);
        if (limit == 1)
            check(!window.meshRepairError().isEmpty() && window.artifactCount() == 1 && window.dataObjectCount() == 1,
                  "Exhausted repair published a partial mesh");
    }
    check(window.meshRepairError().isEmpty() && window.artifactCount() == 2 && window.previewSelectedMesh(),
          "Explicit self-intersection repair did not publish a separate mesh");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty(), "Repaired surface could not be previewed as a solid");
}
void checkRestoreStock(const QString& plugin, const QString& root)
{
    geomart::GeometryArtistMain window;
    auto* restore = window.findChild<QAction*>("actionRestoreInitialStock");
    check(restore && !restore->isEnabled() && !window.restoreInitialStock(), "Empty restore entry");
    check(window.initializeFileImport(plugin), "Restore plugin");
    const auto stock = root + "/restore-stock.off", cutter = root + "/restore-cutter.off";
    fixture(stock, cubeOff(0, 2));
    fixture(cutter, cubeOff(-1, 1));
    check(window.importFile(stock).status == GAFileStatus::Success && window.previewSelectedMesh(), "Restore stock");
    finishPreview(window);
    check(restore->isEnabled() && window.canRestoreInitialStock(), "Loaded stock not restorable");
    check(window.subdividePreview(1), "Restore partition");
    finishPreview(window);
    check(window.importFile(cutter).status == GAFileStatus::Success && window.subtractSelectedMesh(), "Restore cutter");
    finishPreview(window);
    QCoreApplication::processEvents();
    check(window.displayedMeshCount() == 7 && window.spatialOperandModel(), "Restore cut fixture");
    const auto camera = window.spatialCameraMatrix();
    const auto selection = window.findChild<QListWidget*>("importedMeshList")->currentRow();
    restore->trigger();
    check(window.spatialPreviewPending() && !window.restoreInitialStock(),
          "Restore not exclusive");
    window.findChild<QAction*>("actionReset")->trigger();
    finishPreview(window);
    check(window.displayedMeshCount() == 7 && window.spatialOperandModel(), "Stop did not cancel unpublished restore");
    check(window.restoreInitialStock(), "Restore restart");
    finishPreview(window);
    check(window.displayedMeshCount() == 1 && !window.spatialOperandModel() && window.spatialPreviewError().isEmpty(),
          "Restore result missing");
    check(window.artifactCount() == 2 && window.dataObjectCount() == 2 && window.spatialCameraMatrix() == camera,
          "Restore changed imported artifacts or user camera");
    check(window.findChild<QListWidget*>("importedMeshList")->currentRow() == selection, "Restore changed selection");
    check(window.canRestoreInitialStock() && restore->isEnabled(), "Restore entry did not recover");
}
void checkStockPlacement(const QString& plugin, const QString& root)
{
    geomart::GeometryArtistMain window;
    check(window.initializeFileImport(plugin), "Stock pose plugin");
    const auto stock = root + "/stock-frame.off", cutter = root + "/world-cutter.off";
    fixture(stock, cubeOff(0, 2));
    fixture(cutter, cubeOff(10, 11));
    check(window.importFile(stock).status == GAFileStatus::Success && window.previewSelectedMesh(), "Stock pose load");
    finishPreview(window);
    check(window.subdividePreview(1), "Stock pose partition");
    finishPreview(window);
    auto* action = window.findChild<QAction*>("actionSetStockPlacement");
    check(action, "Stock pose menu missing");
    bool seen = false;
    QTimer::singleShot(0,
                       [&]
                       {
                           auto* dialog = window.findChild<QDialog*>("spatialPlacementDialog");
                           if (!dialog)
                               return;
                           seen = true;
                           for (const auto* name : {"poseTranslationX", "poseTranslationY", "poseTranslationZ"})
                               dialog->findChild<QDoubleSpinBox*>(name)->setValue(10);
                           dialog->accept();
                       });
    action->trigger();
    finishPreview(window);
    check(seen && window.spatialPreviewError().isEmpty() && window.displayedMeshCount() == 8,
          "Stock pose dialog changed parts");
    check(window.importFile(cutter).status == GAFileStatus::Success && window.subtractSelectedMesh(),
          "World static GUI cut");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.displayedMeshCount() == 7,
          "GUI cut ignored stock placement");
    const auto output = root + QString::fromUtf8("/\u4e16\u754c stock.off");
    check(window.exportSpatialMesh(output), "World partition export");
    finishPreview(window);
    check(window.spatialMeshExportError().isEmpty(), "World partition export failed");
    QFile file(output);
    check(file.open(QIODevice::ReadOnly), "World stock file missing");
    std::istringstream input(file.readAll().toStdString());
    file.close();
    std::string magic;
    std::size_t vertices, faces, edges;
    input >> magic >> vertices >> faces >> edges;
    check(magic == "OFF" && vertices > 0, "World OFF malformed");
    double lo = 100, hi = -100;
    for (std::size_t i = 0; i < vertices; ++i)
    {
        double x, y, z;
        input >> x >> y >> z;
        check(bool(input) && y >= 10 && y <= 12 && z >= 10 && z <= 12, "World OFF exported local coordinates");
        lo = std::min(lo, x);
        hi = std::max(hi, x);
    }
    check(lo == 10 && hi == 12 && window.displayedMeshCount() == 7, "World export transformed twice or changed parts");
    check(window.artifactCount() == 2, "Stock export altered artifacts");
    const auto camera = window.spatialCameraMatrix();
    const auto tool = window.spatialOperandModel();
    GASpatialPlacementSettings pose;
    pose.translation = {10, 10, 10};
    pose.rotationRadians = std::acos(-1.0) / 2;
    check(window.setStockPlacement(pose), "Rotate cut stock");
    for (bool repair : {false, true})
    {
        const auto unionPath = root + (repair ? "/world-repaired.off" : "/world-union.off");
        saveOffFromMenu(window, repair ? "actionExportRepairedSpatialMesh" : "actionExportSpatialUnion", unionPath, repair);
        check(!window.mergeSpatialPartitions(), "Merge accepted during union export");
        finishPreview(window);
        check(window.spatialMeshExportError().isEmpty() && window.displayedMeshCount() == 7 &&
                  window.dataObjectCount() == 2 && window.artifactCount() == 2 && window.canRestoreInitialStock(),
              "Union export failed or changed the scene");
        QFile united(unionPath);
        check(united.open(QIODevice::ReadOnly), "Missing union OFF");
        std::istringstream solid(united.readAll().toStdString());
        check((solid >> magic >> vertices >> faces >> edges) && magic == "OFF" && vertices && faces, "Invalid union OFF");
        bool innerCorner = false;
        constexpr double tolerance = 1e-8;
        for (std::size_t i = 0; i < vertices; ++i)
        {
            double x, y, z;
            check((solid >> x >> y >> z) && x >= 8 - tolerance && x <= 10 + tolerance && y >= 10 - tolerance &&
                      y <= 12 + tolerance && z >= 10 - tolerance && z <= 12 + tolerance,
                  "Union OFF ignored or repeated stock placement");
            check(std::abs(x - 10) + std::abs(y - 10) + std::abs(z - 10) > tolerance, "Union restored the cut corner");
            if (std::abs(x - 9) + std::abs(y - 11) + std::abs(z - 11) < tolerance)
                innerCorner = true;
        }
        check(innerCorner, "Union lost the rotated cut");
        geomart::GeometryArtistMain reader;
        check(reader.initializeFileImport(plugin) && reader.importFile(unionPath).status == GAFileStatus::Success &&
                  reader.previewSelectedMesh(), "Reopen union OFF");
        finishPreview(reader);
        check(reader.spatialPreviewError().isEmpty() && reader.displayedMeshCount() == 1, "Exported union is not solid");
    }
    pose.rotationRadians = 0;
    check(window.setStockPlacement(pose), "Restore translation for merge");
    auto* merge = window.findChild<QAction*>("actionMergeSpatialPartitions");
    check(merge && window.findChild<QMenu*>("menuEdit")->actions().contains(merge), "Missing stock merge menu");
    merge->trigger();
    check(window.spatialPreviewPending() && !window.restoreInitialStock(), "Merge did not reserve the preview");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.displayedMeshCount() == 1 && window.canRestoreInitialStock() &&
              window.spatialOperandModel() == tool && window.spatialCameraMatrix() == camera,
          "Merge changed the tool, camera or restore point");
    check(window.restoreInitialStock(), "Restore moved stock from the window");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.displayedMeshCount() == 1 && !window.spatialOperandModel(),
          "Restore did not publish the original single body");
    check(window.exportSpatialMesh(output), "Export restored stock");
    finishPreview(window);
    check(window.spatialMeshExportError().isEmpty() && file.open(QIODevice::ReadOnly), "Restored stock OFF missing");
    std::istringstream restored(file.readAll().toStdString());
    check((restored >> magic >> vertices >> faces >> edges) && magic == "OFF" && vertices == 8 && faces == 12,
          "Restore exported an already cut or partitioned mesh");
    unsigned corners = 0;
    for (std::size_t i = 0; i < vertices; ++i)
    {
        double x, y, z;
        check((restored >> x >> y >> z) && (x == 10 || x == 12) && (y == 10 || y == 12) && (z == 10 || z == 12),
              "Restore lost the stock's current world pose");
        corners |= 1u << ((x == 12) + 2 * (y == 12) + 4 * (z == 12));
    }
    check(corners == 0xff, "Restored OFF lost stock corners");
}
void checkMeshExport(const QString& plugin, const QString& root)
{
    geomart::GeometryArtistMain window;
    check(window.initializeFileImport(plugin), "Export plugin initialization");
    check(window.findChild<QAction*>("actionExportSpatialMesh"), "Result export menu missing");
    const auto emptyPath = root + "/empty-result.off";
    fixture(emptyPath, "preserve-empty");
    check(window.exportSpatialMesh(emptyPath), "Empty export was not submitted");
    finishPreview(window);
    check(!window.spatialMeshExportError().isEmpty(), "Empty export did not fail");
    QFile emptyFile(emptyPath);
    check(emptyFile.open(QIODevice::ReadOnly) && emptyFile.readAll() == "preserve-empty",
          "Empty export destroyed destination");
    emptyFile.close();
    const auto stock = root + "/export-stock.off";
    fixture(stock, cubeOff(0, 2));
    check(window.importFile(stock).status == GAFileStatus::Success, "Export stock import");
    check(window.previewSelectedMesh(), "Export stock load");
    finishPreview(window);
    check(window.subdividePreview(1), "Export partition");
    const auto output = root + QString::fromUtf8("/结果 网格.off");
    fixture(output, "sentinel");
    check(!window.exportSpatialMesh(output), "Busy export accepted");
    finishPreview(window);
    const auto cutter = root + "/export-cutter.off";
    fixture(cutter, cubeOff(-1, 1));
    check(window.importFile(cutter).status == GAFileStatus::Success && window.subtractSelectedMesh(),
          "Export cut rejected");
    finishPreview(window);
    check(window.displayedMeshCount() == 7, "Cut did not remove one leaf");
    const auto count = window.dataObjectCount();
    check(window.exportSpatialMesh(output), "Result export rejected");
    check(!window.exportSpatialMesh(output) && !window.subdividePreview() && !window.previewSelectedMesh() &&
              !window.subtractSelectedMesh() && !window.runSphereDemo() && !window.runRandomDemo() &&
              !window.runBunnyDemo() && !window.runSelectedPoseCut({}),
          "Concurrent export/mutation");
    check(window.importFile(stock).status != GAFileStatus::Success, "Concurrent plugin import");
    check(!window.initializeFileImport(plugin), "Plugin unloaded during export");
    window.findChild<QAction*>("actionReset")->trigger(); // Stop must not misreport an already committed file.
    finishPreview(window);
    check(window.spatialMeshExportError().isEmpty(), "Result export failed");
    check(window.dataObjectCount() == count && window.artifactCount() == count && window.displayedMeshCount() == 7,
          "Export published temporary data or changed the scene");
    QFile exported(output);
    check(exported.open(QIODevice::ReadOnly), "Result file missing");
    const auto bytes = exported.readAll();
    exported.close();
    std::istringstream off(bytes.toStdString());
    std::string magic;
    std::size_t vertices = 0, triangles = 0;
    check((off >> magic >> vertices >> triangles) && magic == "OFF" && vertices == 56 && triangles == 84,
          "OFF file does not contain exactly the seven surviving partitions");
    geomart::GeometryArtistMain reader;
    check(reader.initializeFileImport(plugin), "Reader plugin initialization");
    check(reader.importFile(output).status == GAFileStatus::Success, "Partitioned result cannot be read");
    GASpatialPlacementSettings farPose;
    farPose.translation[0] = 1e20;
    check(window.setStockPlacement(farPose) && window.exportSpatialMesh(output, true), "Submit far-placed union");
    finishPreview(window);
    check(!window.spatialMeshExportError().isEmpty() && exported.open(QIODevice::ReadOnly) && exported.readAll() == bytes,
          "Union collapsed at OFF precision replaced a previous export");
    exported.close();
    check(window.exportRepairedSpatialMesh(output, {}), "Submit repair after precision collapse");
    finishPreview(window);
    check(!window.spatialMeshExportError().isEmpty() && exported.open(QIODevice::ReadOnly) && exported.readAll() == bytes,
          "Failed repaired export replaced destination");
    exported.close();
    check(window.setStockPlacement({}), "Restore stock after rejected export");
    GAMeshInputRepairOptions limited;
    limited.maximumVertices = 1;
    check(window.exportRepairedSpatialMesh(output, limited), "Submit budget-limited repair");
    finishPreview(window);
    check(window.spatialMeshExportError().contains("budget") && window.displayedMeshCount() == 7 &&
              exported.open(QIODevice::ReadOnly) && exported.readAll() == bytes, "Repair ignored export options");
    exported.close();
    GAMeshInputRepairOptions invalidIterations;
    invalidIterations.repairSelfIntersections = true;
    invalidIterations.maximumSelfIntersectionIterations = 0;
    check(window.exportRepairedSpatialMesh(output, invalidIterations), "Submit export with invalid iteration limit");
    finishPreview(window);
    check(window.spatialMeshExportError().contains("iteration") && exported.open(QIODevice::ReadOnly) &&
              exported.readAll() == bytes, "Repaired export ignored the self-intersection iteration limit");
    exported.close();
    check(window.exportSpatialMesh(root + "/missing/result.off"), "Async write failure not accepted");
    finishPreview(window);
    check(!window.spatialMeshExportError().isEmpty(), "Write failure lost diagnostic");
    check(!window.exportSpatialMesh(root + "/result.obj"), "Unsupported suffix accepted");
    check(exported.open(QIODevice::ReadOnly) && exported.readAll() == bytes, "Failed request damaged previous file");
    exported.close();
    check(window.exportSpatialMesh(output), "Export cannot restart after failure");
    finishPreview(window);
    check(window.spatialMeshExportError().isEmpty(), "Successful restart retained old error");
    const auto closePath = root + "/close-during-export.off";
    {
        geomart::GeometryArtistMain closing;
        check(closing.initializeFileImport(plugin), "Shutdown export plugin");
        check(closing.importFile(stock).status == GAFileStatus::Success && closing.previewSelectedMesh(),
              "Shutdown export fixture");
        finishPreview(closing);
        check(closing.exportSpatialMesh(closePath), "Shutdown export rejected");
    }
    QFile closedExport(closePath);
    check(closedExport.open(QIODevice::ReadOnly) && closedExport.readAll().startsWith("OFF"),
          "Window unloaded plugin before active export completed");
}

void checkRandomReplayFile(const QString& directory)
{
    const QString path = directory + QString::fromUtf8("/\u5207\u524a.garandom");
    const auto read = [&]
    {
        QFile file(path);
        check(file.open(QIODevice::ReadOnly), "Cannot read random replay fixture");
        return file.readAll();
    };
    geomart::GeometryArtistMain window;
    fixture(path, "previous file");
    check(!window.exportRandomReplay(path) && read() == "previous file", "Empty session replaced existing file");
    check(window.runRandomDemo({.poses = 3}), "Random file fixture did not start");
    check(!window.exportRandomReplay(path) && read() == "previous file", "Busy save replaced existing file");
    finishPreview(window);
    check(window.exportRandomReplay(path), "Saving accepted random inputs failed");
    const auto bytes = read();
    check(bytes.startsWith("GA_RANDOM_DEMO 1\n") && bytes.endsWith("END\n"), "Unexpected replay format");
    geomart::GeometryArtistMain fresh;
    check(fresh.replayRandomDemo(path) && !fresh.replayRandomDemo(path), "Fresh session replay or busy guard failed");
    finishPreview(fresh);
    check(fresh.publishedPoseCount() == 3 && fresh.displayedMeshCount() == window.displayedMeshCount(),
          "File replay did not publish the saved run");
    check(fresh.exportRandomReplay(path) && read() == bytes, "Background replay changed the saved input");
    fixture(path, "broken");
    check(fresh.replayRandomDemo(path), "Malformed file rejected before background loading");
    finishPreview(fresh);
    check(fresh.publishedPoseCount() == 3 && !fresh.exportRandomReplay(path) && read() == "broken",
          "Failed replay changed the preview or exported stale inputs");
    const auto report = directory + "/failed-random.json";
    check(fresh.exportDemoReport(report) && QJsonDocument::fromJson(readDemoFile(report)).object().value("status") == "failed",
          "Random file failure was not reported");
    fixture(path, bytes);
    check(fresh.replayRandomDemo(path), "Random replay restart rejected");
    auto* stop = fresh.findChild<QAction*>("actionReset");
    check(stop, "Missing Stop action");
    stop->trigger();
    finishPreview(fresh);
    check(fresh.publishedPoseCount() == 3 && !fresh.exportRandomReplay(path), "Stopped replay published input");
    check(fresh.replayRandomDemo(path), "Restart after cancellation rejected");
    finishPreview(fresh);
    check(fresh.exportRandomReplay(path) && read() == bytes, "Restart failed to restore the actual inputs");
}

void checkRandomMenu(const QString& directory)
{
    geomart::GeometryArtistMain window;
    auto* run = window.findChild<QAction*>("actionRunRandomDemo");
    auto* replay = window.findChild<QAction*>("actionReplayRandomDemo");
    auto* save = window.findChild<QAction*>("actionExportRandomReplay");
    auto* edit = window.findChild<QMenu*>("menuEdit");
    auto* file = window.findChild<QMenu*>("menuFile");
    check(run && replay && save && edit && file && edit->actions().contains(run) && edit->actions().contains(replay) &&
              file->actions().contains(save), "Missing random demo menu entries");

    const auto chooseSettings = [&](bool accept)
    {
        bool correct = false;
        QTimer::singleShot(0, &window, [&]
        {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto* seed = dialog->findChild<QDoubleSpinBox*>("randomSeed");
            auto* poses = dialog->findChild<QSpinBox*>("randomPoses");
            auto* depth = dialog->findChild<QSpinBox*>("randomDepth");
            auto* rotation = dialog->findChild<QDoubleSpinBox*>("randomRotation");
            const GARandomDemoSettings defaults;
            correct = seed && poses && depth && rotation && seed->value() == defaults.seed &&
                      seed->decimals() == 0 && seed->minimum() == 0 &&
                      seed->maximum() == std::numeric_limits<std::uint32_t>::max() &&
                      poses->value() == defaults.poses && poses->minimum() == 1 &&
                      poses->maximum() == GARandomDemoSettings::MaximumPoses &&
                      depth->value() == defaults.partitionDepth && depth->minimum() == 0 &&
                      depth->maximum() == GARandomDemoSettings::MaximumPartitionDepth &&
                      rotation->value() == defaults.rotationDegrees && rotation->minimum() == 0 &&
                      rotation->maximum() == 180;
            if (!correct || !accept)
            {
                dialog->reject();
                return;
            }
            seed->setValue(seed->maximum());
            poses->setValue(2);
            depth->setValue(0);
            rotation->setValue(27.5);
            dialog->accept();
        });
        run->trigger();
        check(correct, "Incorrect random demo parameter controls");
    };
    chooseSettings(false);
    check(!window.spatialPreviewPending() && window.displayedMeshCount() == 0, "Cancelled dialog started a run");
    save->trigger();
    check(window.statusBar()->currentMessage().contains("before exporting"), "Empty session offered an export");
    chooseSettings(true);
    check(window.spatialPreviewPending(), "Run menu did not start the preview");
    for (auto* action : {run, replay, save})
        action->trigger();
    finishPreview(window);
    check(window.publishedPoseCount() == 2 && window.displayedMeshCount() == 1, "Unexpected random menu result");

    const QString basename = QString::fromUtf8("random-\u5207\u524a");
    const QString path = directory + "/" + basename + ".garandom";
    const auto chooseFile = [&](QAction* action, QFileDialog::AcceptMode mode)
    {
        bool correct = false;
        QTimer::singleShot(0, &window, [&]
        {
            auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto* name = dialog->findChild<QLineEdit*>("fileNameEdit");
            correct = name && dialog->acceptMode() == mode && dialog->selectedNameFilter().contains("*.garandom");
            if (!correct)
            {
                dialog->reject();
                return;
            }
            dialog->setDirectory(directory);
            name->setText(mode == QFileDialog::AcceptSave ? basename : QFileInfo(path).fileName());
            QMetaObject::invokeMethod(dialog, "accept");
        });
        action->trigger();
        check(correct, "Incorrect random replay file chooser");
    };
    chooseFile(save, QFileDialog::AcceptSave);
    QFile stored(path);
    check(stored.open(QIODevice::ReadOnly), "Export menu did not append .garandom");
    const auto recipe = gaReadRandomDemoReplay(stored.readAll().toStdString());
    stored.close();
    const GARandomDemoSettings defaults;
    check(recipe.settings.seed == std::numeric_limits<std::uint32_t>::max() && recipe.settings.poses == 2 &&
              recipe.settings.partitionDepth == 0 && recipe.settings.rotationDegrees == 27.5 &&
              recipe.settings.translationStep == defaults.translationStep &&
              recipe.settings.translationLimit == defaults.translationLimit, "Dialog settings changed during export");
    chooseFile(replay, QFileDialog::AcceptOpen);
    check(window.spatialPreviewPending(), "Replay menu did not start a run");
    finishPreview(window);
    check(window.publishedPoseCount() == 2 && window.spatialPreviewError().isEmpty(), "Replay menu failed");
}

GAQtRhiRenderWindow& previewRenderer(QWidget& container)
{
    for (auto* native : QGuiApplication::allWindows())
        if (native->objectName() == "spatialPreviewRenderWindow" && container.window()->windowHandle() &&
            container.window()->windowHandle()->isAncestorOf(native))
            if (auto* renderer = dynamic_cast<GAQtRhiRenderWindow*>(native))
                return *renderer;
    throw std::runtime_error("Native preview window missing");
}

QImage nextPreviewImage(QWidget& container)
{
    auto& renderer = previewRenderer(container);
    const auto before = renderer.submittedFrames();
    renderer.requestUpdate();
    QElapsedTimer timer;
    timer.start();
    while (renderer.submittedFrames() == before && renderer.renderingError().isEmpty() && timer.elapsed() < 10000)
    {
        QApplication::processEvents();
        QThread::msleep(1);
    }
    check(renderer.submittedFrames() > before && renderer.renderingError().isEmpty(), "Native frame not submitted");
    return renderer.lastImage();
}

void checkVisibleSolid(QWidget& container)
{
    const auto pixels = nextPreviewImage(container);
    check(!pixels.isNull() && pixels.pixelColor(pixels.width() / 2, pixels.height() / 2) != pixels.pixelColor(0, 0),
          "Solid missing from the viewport framebuffer");
}

void checkWorkflowSteps(const QString& directory, bool native)
{
    geomart::GeometryArtistMain window;
    if (native)
        window.show();
    auto* viewport = window.findChild<QWidget*>("spatialPreviewViewport");
    auto* empty = window.findChild<QLabel*>("workflowEmptyState");
    check(viewport && empty, "Missing workflow viewport");
    const auto select = [&](const char* name)
    {
        auto* button = window.findChild<QToolButton*>(name);
        check(button, "Missing workflow step");
        button->click();
        check(button->isChecked(), "Workflow selection lost");
    };
    select("workflowToolpath");
    check(!empty->isHidden() && window.displayedMeshCount() == 0, "Missing path displayed stale geometry");
    const QString stock = directory + "/stock.off", cutter = directory + "/cutter.off";
    fixture(stock, cubeOff(0, 2));
    fixture(cutter, cubeOff(-1, 1));
    check(window.importFile(stock).status == GAFileStatus::Success && window.previewSelectedMesh(), "Load stock");
    finishPreview(window);
    check(window.displayedMeshCount() == 0, "Stock publication replaced the selected toolpath");
    select("workflowStock");
    check(window.displayedMeshCount() == 1 && empty->isHidden(), "Initial stock missing");
    check(window.importFile(cutter).status == GAFileStatus::Success, "Import cutter");
    GAPoseCutSettings move;
    move.rotationRadians = 0;
    move.translationStep = .25;
    check(window.runSelectedPoseCut(move), "Start sampled cuts");
    select("workflowToolpath");
    finishPreview(window);
    const auto published = window.publishedPoseCount();
    check(published == 5 && window.displayedMeshCount() == 1 && empty->isHidden(),
          "Prepared toolpath missing after async publication");
    QImage path;
    if (native)
    {
        path = nextPreviewImage(*viewport);
        check(!path.isNull(), "Missing toolpath framebuffer");
        const auto background = path.pixel(0, 0);
        bool foundLine = false;
        for (int y = 0; y < path.height() && !foundLine; ++y)
            for (int x = 0; x < path.width() && !foundLine; ++x)
                foundLine = path.pixel(x, y) != background;
        check(foundLine, "Toolpath produced no visible pixels");
    }
    select("workflowCutter");
    check(window.displayedMeshCount() == 1 && !window.spatialOperandModel(), "Cutter step showed the result overlay");
    if (native)
        check(nextPreviewImage(*viewport) != path, "Cutter and toolpath have identical pixels");
    select("workflowMachinedStock");
    check(window.displayedMeshCount() && window.spatialOperandModel() && !window.spatialPreviewPending() &&
              window.publishedPoseCount() == published, "Step selection changed cutting state");
    check(window.previewSelectedMesh(), "Replace stock");
    finishPreview(window);
    select("workflowToolpath");
    check(window.displayedMeshCount() == 0 && !empty->isHidden(), "Replacement retained the preceding plan");
    select("workflowCutter");
    check(window.displayedMeshCount() == 0, "Replacement retained the preceding cutter");
}
void checkBunnyEntry(const QString& directory, bool nativeWindow)
{
    geomart::GeometryArtistMain window;
    if (nativeWindow)
    {
        window.resize(800, 600);
        window.show();
    }
    auto* action = window.findChild<QAction*>("actionRunBunnyDemo");
    auto* edit = window.findChild<QMenu*>("menuEdit");
    auto* stop = window.findChild<QAction*>("actionReset");
    auto* progress = window.findChild<QProgressBar*>("poseCutProgress");
    check(action && edit && edit->actions().contains(action) && stop && progress, "Missing Bunny menu or controls");

    const auto choose = [&](bool accept, GABunnyRunSettings settings = {})
    {
        bool defaults = false, dependencies = false;
        QTimer::singleShot(0, &window, [&]
        {
            auto* dialog = window.findChild<QDialog*>("bunnyRunDialog");
            if (!dialog)
                return;
            auto* detail = dialog->findChild<QComboBox*>("bunnyDetail");
            auto* depth = dialog->findChild<QSpinBox*>("bunnyDepth");
            auto* axes = dialog->findChild<QCheckBox*>("bunnyAxes");
            auto* cut = dialog->findChild<QCheckBox*>("bunnyCut");
            auto* angle = dialog->findChild<QDoubleSpinBox*>("bunnyAngle");
            auto* precision = dialog->findChild<QCheckBox*>("bunnyQuantizeInput");
            if (!(detail && depth && axes && cut && angle && precision))
            {
                dialog->reject();
                return;
            }
            defaults = detail->count() == 2 && detail->currentIndex() == 0 && depth->value() == 3 &&
                       depth->minimum() == 0 && depth->maximum() == 3 && axes->isChecked() && cut->isChecked() &&
                       precision->isChecked() && angle->value() == 5 && angle->minimum() == 1 && angle->maximum() == 90;
            axes->setChecked(false);
            dependencies = !cut->isEnabled() && !angle->isEnabled();
            axes->setChecked(true);
            cut->setChecked(false);
            dependencies &= cut->isEnabled() && !angle->isEnabled();
            cut->setChecked(true);
            dependencies &= angle->isEnabled();
            detail->setCurrentIndex(static_cast<int>(settings.detail));
            depth->setValue(static_cast<int>(settings.partitionDepth));
            angle->setValue(settings.rotationStepDegrees);
            cut->setChecked(settings.cutDuringReorientation);
            axes->setChecked(settings.threeAxes);
            precision->setChecked(settings.quantizeInput);
            if (accept)
                dialog->accept();
            else
                dialog->reject();
        });
        action->trigger();
        check(defaults && dependencies, "Incorrect Bunny controls, defaults or turn dependencies");
    };
    choose(false);
    check(!window.spatialPreviewPending() && !window.runBunnyDemo({2}) && !window.runBunnyDemo({0, 4}),
          "Invalid or cancelled Bunny request started work");
    choose(true);
    check(window.spatialPreviewPending() && !window.runBunnyDemo() && !window.runSphereDemo() &&
              !window.subdividePreview(), "Concurrent edit during Bunny planning");
    stop->trigger();
    finishPreview(window);
    check(!window.exportDemoReplay(directory + "/cancelled.gademo"), "Cancelled planning exported an input");
    check(window.displayedMeshCount() == 0 && window.publishedPoseCount() == 0, "Stopped planning replaced stock");

    const auto prefix = [&](GABunnyRunSettings settings)
    {
        const auto connection = QObject::connect(progress, &QProgressBar::valueChanged, &window, [&](int n)
        {
            if (n == 3)
                stop->trigger();
        });
        choose(true, settings);
        finishPreview(window, 120000);
        QObject::disconnect(connection);
        check(window.publishedPoseCount() == 3 && window.spatialPreviewError().isEmpty(),
              "Bunny menu did not publish and stop at three operations");
        const auto path = directory + "/bunny-prefix.json";
        check(window.exportPoseReport(path), "Missing Bunny pose report");
        QFile report(path);
        check(report.open(QIODevice::ReadOnly), "Cannot read Bunny pose report");
        const auto json = QJsonDocument::fromJson(report.readAll()).object();
        check(json.value("status") == "cancelled" && json.value("published").toInt() == 3 &&
                  json.value("counters").toObject().value("booleans").toInt() > 0,
              "Stopped Bunny run lost its three published cuts");
        const auto summary = directory + "/bunny-demo.json";
        check(window.exportDemoReport(summary), "Bunny summary unavailable");
        const auto demo = QJsonDocument::fromJson(readDemoFile(summary)).object();
        check(demo.value("scenario") == "bunny" && demo.value("status") == "cancelled" &&
                  demo.value("pose_report").toObject() == json &&
                  demo.value("planning_statistics").toObject().value("target_faces").toInt() > 0,
              "Bunny summary lost planning statistics or published cuts");
        const auto replay = directory + "/bunny.gademo";
        check(window.exportDemoReplay(replay), "Bunny plan unavailable to shared replay");
        const auto bunny = gaReadDemoReplay(readDemoFile(replay).toStdString());
        check(bunny.metadata.scenario == "bunny" && bunny.motion.operations.size() == std::size_t(json.value("planned").toInt()),
              "Stopped Bunny replay lost the unexecuted suffix");
        const auto coordinate = settings.quantizeInput ? GAMeshCarvingPolicy::DefaultCoordinateDenominator : 0u;
        const auto quaternion = settings.quantizeInput ? GAMeshCarvingPolicy::DefaultQuaternionDenominator : 0u;
        const auto params = demo.value("parameters").toObject();
        check(bunny.stockPrecision == GAGeometryInputPrecision{coordinate} &&
                  bunny.motion.sourcePrecision == GAGeometryInputPrecision{coordinate} &&
                  bunny.motion.posePrecision == ga::coordinates::PoseInputPrecision{coordinate, quaternion} &&
                  params.value("stock_input_denominator").toInteger(-1) == coordinate &&
                  params.value("operand_input_denominator").toInteger(-1) == coordinate &&
                  params.value("translation_input_denominator").toInteger(-1) == coordinate &&
                  params.value("quaternion_input_denominator").toInteger(-1) == quaternion,
              "Bunny menu precision differs from the saved recipe or run report");
        return json.value("planned").toInt();
    };
    const int coarse = prefix({0, 1, true, true, 90});
    check(coarse > 0 && window.displayedMeshCount() == 8,
          "Coarse axes, turn sampling or octree settings did not reach the planner");
    const int withoutTurns = prefix({0, 0, true, false, 90});
    // The coarse preset uses 21 layers, each with three axis passes. Each turn is at most 180 degrees.
    check(coarse > withoutTurns && coarse - withoutTurns <= 2 * (21 * 3 - 1),
          "Disabling turn cuts or changing the maximum angle did not affect the plan");
    const int fine = prefix({1, 0, false, false, 5, false});
    check(fine > coarse && fine < 27000 && window.displayedMeshCount() == 1,
          "Fine fixed-Z settings did not reach the planner");
    std::cout << "Bunny planned operations: coarse with turns " << coarse << ", without turns " << withoutTurns
              << ", fine fixed Z " << fine << '\n';
    if (nativeWindow)
    {
        auto* viewport = window.findChild<QWidget*>("spatialPreviewViewport");
        check(viewport != nullptr, "Missing Bunny viewport");
        checkVisibleSolid(*viewport);
    }
}

void checkSphereEntry(const QString& directory, bool nativeWindow)
{
    geomart::GeometryArtistMain window;
    if (nativeWindow)
    {
        window.resize(800, 600);
        window.show();
    }
    auto* action = window.findChild<QAction*>("actionRunSphereDemo");
    auto* edit = window.findChild<QMenu*>("menuEdit");
    auto* stop = window.findChild<QAction*>("actionReset");
    auto* progress = window.findChild<QProgressBar*>("poseCutProgress");
    check(edit && action && edit->actions().contains(action) && action->isEnabled(), "Missing Edit menu Sphere action");
    check(stop && progress, "Missing preview controls");

#ifdef GA_FILE_PLUGIN_NAME
    const auto stock = directory + "/sphere-input.off";
    fixture(stock, cubeOff(-2, 2));
    check(window.importFile(stock).status == GAFileStatus::Success, "Sphere import fixture failed");
#else
    (void)directory;
#endif
    const auto artifacts = window.artifactCount();
    const auto objects = window.dataObjectCount();
    // Exercise both modal dialogs through the same QAction as the user.
    auto choose = [&](std::optional<int> level, std::optional<int> depth)
    {
        bool levelSeen = false, depthSeen = false;
        QTimer::singleShot(0, &window, [&]
        {
            auto* picker = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if (!picker)
                return;
            levelSeen = picker->inputMode() == QInputDialog::IntInput && picker->intMinimum() == 1 &&
                        picker->intMaximum() == 10 && picker->intValue() == 1;
            if (!level)
            {
                picker->reject();
                return;
            }
            picker->setIntValue(*level);
            picker->accept();
            QTimer::singleShot(0, &window, [&]
            {
                auto* octree = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                if (!octree)
                    return;
                depthSeen = octree->inputMode() == QInputDialog::IntInput && octree->intMinimum() == 0 &&
                            octree->intMaximum() == 3 && octree->intValue() == 1;
                if (depth)
                {
                    octree->setIntValue(*depth);
                    octree->accept();
                }
                else
                    octree->reject();
            });
        });
        action->trigger();
        check(levelSeen && depthSeen == level.has_value(), "Incorrect Sphere picker range, default, or ordering");
    };
    choose(std::nullopt, std::nullopt);
    choose(10, std::nullopt);
    check(!window.spatialPreviewPending() && window.displayedMeshCount() == 0, "Cancelled dialog replaced preview");
    check(!window.runSphereDemo(11, 1) && !window.runSphereDemo(1, 4), "Invalid Sphere settings accepted");
    choose(1, 1);
    check(window.spatialPreviewPending() && !window.runSphereDemo() && !window.subdividePreview() &&
              !window.previewSelectedMesh() && !window.runSelectedPoseCut({}), "Concurrent Sphere scene mutation");
    stop->trigger();
    finishPreview(window);
    check(window.displayedMeshCount() == 0 && window.publishedPoseCount() == 0, "Stopped Sphere advanced");

    choose(1, 1);
    finishPreview(window, 90000);
    check(window.spatialPreviewError().isEmpty() && window.publishedPoseCount() == 32 &&
              window.displayedMeshCount() == 8 && !progress->isHidden() && progress->value() == 32,
          "Default menu selection did not complete 32 cuts across eight leaves");
    choose(2, 0);
    finishPreview(window, 90000);
    check(window.spatialPreviewError().isEmpty() && window.publishedPoseCount() == 64 &&
              window.displayedMeshCount() == 1 && progress->maximum() == 64 && progress->value() == 64,
          "Non-default menu selection did not complete 64 cuts on one stock block");
    if (nativeWindow)
    {
        auto* viewport = window.findChild<QWidget*>("spatialPreviewViewport");
        check(viewport != nullptr, "Missing Sphere viewport");
        checkVisibleSolid(*viewport);
    }
    check(window.artifactCount() == artifacts && window.dataObjectCount() == objects,
          "Sphere demo modified imported assets");
}
#endif

void checkImport(const QString& plugin, const QString& root, [[maybe_unused]] bool nativeWindow)
{
    geomart::GeometryArtistMain window;
    if (nativeWindow)
    {
        window.resize(800, 600);
        window.show();
    }
    auto* action = window.findChild<QAction*>("actionopen_file");
    auto* menu = window.findChild<QMenu*>("menuFile");
    auto* list = window.findChild<QListWidget*>("importedMeshList");
    check(action && menu && list, "Missing import UI");
    check(menu->actions().contains(action), "Open action is not in the File menu");
    check(!action->shortcut().isEmpty(), "Missing native Open shortcut");
    check(action->isEnabled(), "Default build-tree plugin discovery failed");
    check(window.initializeFileImport(plugin), "Plugin initialization failed");
    check(action->isEnabled(), "Open action disabled with a working plugin");

    bool openedDialog = false;
    QTimer::singleShot(0, &window, [&]
    {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        openedDialog = dialog != nullptr;
        if (dialog)
        {
            dialog->reject();
        }
    });
    action->trigger();
    check(openedDialog, "Open action is not connected to a file picker");
    check(window.artifactCount() == 0 && list->count() == 0, "Cancelled dialog published data");

    const QString triangle = root + QString::fromUtf8("/triangle-测试.obj");
    fixture(triangle, "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    const auto first = window.importFile(triangle);
    check(first.status == GAFileStatus::Success, "UI import failed");
    check(window.artifactCount() == 1 && window.dataObjectCount() == 1 && list->count() == 1,
          "Import must publish one data object, artifact and UI item");
    check(list->item(0)->data(Qt::UserRole).toULongLong() == first.artifact,
          "UI item does not reference its Artifact");
    check(list->item(0)->text().contains("3 vertices") && list->item(0)->text().contains("1 triangles"),
          "Missing geometry counts");
    check(QApplication::overrideCursor() == nullptr, "Import left the wait cursor active");

    check(window.importFile({}).status == GAFileStatus::Cancelled, "Empty selection is not cancellation");
    check(window.importFile(root + "/missing.obj").status == GAFileStatus::OpenFailed, "Missing file status");
    const QString invalid = root + "/invalid.obj";
    fixture(invalid, "not a mesh\n");
    check(window.importFile(invalid).status == GAFileStatus::ParseFailed, "Malformed file status");
    check(window.artifactCount() == 1 && window.dataObjectCount() == 1 && list->count() == 1,
          "Cancelled/failed imports changed workbench state");
    check(QApplication::overrideCursor() == nullptr, "Failure left the wait cursor active");
    check(!window.initializeFileImport(root + "/missing-plugin"), "Plugin replacement destroyed active session");
    check(action->isEnabled(), "Rejected replacement disabled the existing session");
    const auto second = window.importFile(triangle);
    check(second.status == GAFileStatus::Success && second.artifact != first.artifact && list->count() == 2,
          "Repeated import did not retain both artifacts");
#ifdef GA_APP_SPATIAL_PREVIEW
    auto* viewport = window.findChild<QWidget*>("spatialPreviewViewport");
    check(viewport, "RHI viewport missing");
    auto* workspace = window.findChild<QSplitter*>("spatialWorkspace");
    auto* toolbar = window.findChild<QToolBar*>("geometryToolBar");
    auto* open = window.findChild<QAction*>("actionopen_file");
    check(workspace && workspace->orientation() == Qt::Horizontal && workspace->count() == 2 &&
              workspace->widget(0)->isAncestorOf(list) && workspace->widget(1)->isAncestorOf(viewport),
          "Expected geometry inputs beside the live viewport");
    check(toolbar && toolbar->actions().contains(open), "Toolbar lost the mesh import action");
    const auto stock = root + "/stock.off", cutter = root + "/cutter.off";
    fixture(stock, cubeOff(0, 2));
    fixture(cutter, cubeOff(-1, 1));
    check(window.importFile(stock).status == GAFileStatus::Success, "Stock import failed");
    auto* preview = window.findChild<QAction*>("actionChangeTarget");
    auto* partition = window.findChild<QAction*>("actionSubdivideMesh");
    auto* subtract = window.findChild<QAction*>("actionDoboolean");
    auto* stop = window.findChild<QAction*>("actionReset");
    check(preview && partition && subtract && stop, "Missing preview action");
    preview->trigger();
    check(window.spatialPreviewPending() && !window.previewSelectedMesh(), "Busy load accepted");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.displayedMeshCount() == 1, "Solid preview failed");
    if (nativeWindow)
        checkVisibleSolid(*viewport);
    const auto beforeCamera = nativeWindow ? nextPreviewImage(*viewport) : QImage{};
    const auto fitted = window.spatialCameraMatrix();
    check(fitted.has_value(), "Camera missing after load");
    const auto drag = [&](Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
    {
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(80, 80), QPointF(80, 80), button, button, modifiers);
        QApplication::sendEvent(viewport, &press);
        QMouseEvent move(QEvent::MouseMove, QPointF(110, 95), QPointF(110, 95), Qt::NoButton, button, modifiers);
        QApplication::sendEvent(viewport, &move);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(110, 95), QPointF(110, 95), button, Qt::NoButton,
                            modifiers);
        QApplication::sendEvent(viewport, &release);
    };
    drag(Qt::LeftButton, Qt::NoModifier);
    const auto orbited = window.spatialCameraMatrix();
    check(orbited != fitted, "Mouse orbit not connected");
    drag(Qt::LeftButton, Qt::ShiftModifier);
    check(window.spatialCameraMatrix() != orbited, "Shift pan not connected");
    const auto panned = window.spatialCameraMatrix();
    drag(Qt::MiddleButton, Qt::NoModifier);
    check(window.spatialCameraMatrix() != panned, "Middle pan not connected");
    const auto beforeWheel = window.spatialCameraMatrix();
    QWheelEvent wheel(QPointF(100, 100), QPointF(100, 100), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(viewport, &wheel);
    check(window.spatialCameraMatrix() != beforeWheel, "Angle wheel zoom not connected");
    const auto beforeTrackpad = window.spatialCameraMatrix();
    QWheelEvent trackpad(QPointF(100, 100), QPointF(100, 100), QPoint(0, 20), {}, Qt::NoButton, Qt::NoModifier,
                         Qt::ScrollUpdate, false);
    QApplication::sendEvent(viewport, &trackpad);
    check(window.spatialCameraMatrix() != beforeTrackpad, "Pixel wheel zoom not connected");
    check(!window.spatialPreviewPending(), "Camera queued geometry work");
    if (nativeWindow)
    {
        check(nextPreviewImage(*viewport) != beforeCamera, "Camera input did not change visible pixels");
        check(previewRenderer(*viewport).batchStatistics().uploadedMeshes == 0, "Camera input reuploaded geometry");
    }
    auto* fitAction = window.findChild<QAction*>("actionFitSpatialPreview");
    check(fitAction && fitAction->shortcutContext() == Qt::WidgetWithChildrenShortcut, "Missing scoped fit shortcut");
    fitAction->trigger();
    check(window.spatialCameraMatrix() == orbited, "Fit did not restore framing with the current orbit");
    auto* panTool = window.findChild<QAction*>("actionPanTool");
    auto* orbitTool = window.findChild<QAction*>("actionOrbitTool");
    check(panTool && orbitTool && orbitTool->isChecked() && toolbar->actions().contains(fitAction),
          "Missing camera tools or shared fit action");
    panTool->trigger();
    drag(Qt::LeftButton, Qt::NoModifier);
    check(panTool->isChecked() && !orbitTool->isChecked() && window.spatialCameraMatrix() == panned,
          "Pan tool did not match Shift-drag");
    orbitTool->trigger();
    fitAction->trigger();
    QApplication::sendEvent(viewport, &wheel);
    QKeyEvent fitKey(QEvent::KeyPress, Qt::Key_F, Qt::NoModifier);
    QApplication::sendEvent(viewport, &fitKey);
    check(window.spatialCameraMatrix() == orbited, "Viewport F key did not fit");
    drag(Qt::MiddleButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &trackpad);
    const auto userView = window.spatialCameraMatrix();
    check(userView != orbited, "Expected a manually framed view before the cut");
    bool openedDepthDialog = false;
    QTimer::singleShot(0, &window, [&] {
        if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget()))
        {
            openedDepthDialog = true;
            dialog->setIntValue(1);
            dialog->accept();
        }
    });
    partition->trigger();
    finishPreview(window);
    check(openedDepthDialog && window.displayedMeshCount() == 8, "Subdivision action failed");
    check(window.spatialCameraMatrix() == userView, "Subdivision reset the camera");
    check(window.importFile(cutter).status == GAFileStatus::Success, "Cutter import failed");
    subtract->trigger();
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.displayedMeshCount() == 7, "Cut failed");
    check(window.spatialCameraMatrix() == userView, "Subtraction reset the camera");
    list->setCurrentRow(0);
    preview->trigger();
    finishPreview(window);
    check(!window.spatialPreviewError().isEmpty() && window.displayedMeshCount() == 7, "Invalid solid replaced preview");
    check(window.spatialCameraMatrix() == userView, "Failed replacement reset the camera");
    list->setCurrentRow(3);
    QTemporaryDir reports;
    check(reports.isValid(), "Cannot create report directory");
    const auto reportBase = reports.filePath(QString::fromUtf8("运行报告"));
    const auto reportPath = reportBase + ".json";
    const auto readReport = [](const QString& path)
    {
        QFile file(path);
        check(file.open(QIODevice::ReadOnly), "Cannot read saved report");
        return file.readAll();
    };
    auto* exportReport = window.findChild<QAction*>("actionExportPoseReport");
    check(exportReport && menu->actions().contains(exportReport), "File menu is missing pose export");
    check(!window.exportPoseReport(reportPath) && !QFile::exists(reportPath), "Idle state exported a report");
    auto* poseAction = window.findChild<QAction*>("actionRunPoseCut");
    check(poseAction && window.findChild<QMenu*>("menuEdit")->actions().contains(poseAction) && poseAction->isEnabled(),
          "Missing pose action");
    bool poseDialogOpened = false;
    QTimer::singleShot(0, &window,
                       [&]
                       {
                           if (auto* dialog = window.findChild<QDialog*>("poseCutDialog"))
                           {
                               poseDialogOpened = true;
                               dialog->reject();
                           }
                       });
    poseAction->trigger();
    check(poseDialogOpened && !window.spatialPreviewPending(), "Cancelled pose dialog started work");
    QTimer::singleShot(0, &window,
                       [&]
                       {
                           if (auto* dialog = window.findChild<QDialog*>("poseCutDialog"))
                           {
                               dialog->findChild<QDoubleSpinBox*>("poseTranslationX")->setValue(.5);
                               dialog->findChild<QDoubleSpinBox*>("poseTranslationStep")->setValue(.25);
                               dialog->findChild<QDoubleSpinBox*>("poseAngle")->setValue(10);
                               dialog->findChild<QDoubleSpinBox*>("poseRotationStep")->setValue(10);
                               dialog->accept();
                           }
                       });
    poseAction->trigger();
    check(window.spatialPreviewPending(), "Pose menu did not start worker");
    auto* progress = window.findChild<QProgressBar*>("poseCutProgress");
    check(progress && !progress->isHidden() && progress->minimum() == 0 && progress->maximum() == 0,
          "Preparing pose cut has no busy indicator");
    check(!window.runSelectedPoseCut({}), "Busy pose submission accepted");
    finishPreview(window);
    check(window.spatialPreviewError().isEmpty() && window.publishedPoseCount() == 3,
          "Pose menu did not publish all samples");
    check(progress->maximum() == 3 && progress->value() == 3 && window.statusBar()->currentMessage().contains("Completed"),
          "Completed pose progress not delivered");
    check(window.spatialCameraMatrix() == userView, "Pose sequence reset user camera");
    bool saveDialogOpened = false;
    QTimer::singleShot(0, &window, [&]
    {
        if (auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget()))
        {
            saveDialogOpened = dialog->acceptMode() == QFileDialog::AcceptSave &&
                               dialog->nameFilters().contains("Slow steps CSV (*.csv)");
            dialog->setDirectory(reports.path());
            auto* filename = dialog->findChild<QLineEdit*>("fileNameEdit");
            if (!filename)
            {
                dialog->reject();
                return;
            }
            filename->setText(QFileInfo(reportBase).fileName());
            QMetaObject::invokeMethod(dialog, "accept");
        }
    });
    exportReport->trigger();
    check(saveDialogOpened, "File menu did not open a save dialog");
    check(QFile::exists(reportPath), qPrintable(QStringLiteral("Missing JSON report. Window status: ") +
                                               window.statusBar()->currentMessage()));
    const auto reportBytes = readReport(reportPath);
    const auto report = QJsonDocument::fromJson(reportBytes).object();
    check(report.value("status") == "completed" && report.value("planned").toInt() == 3 &&
              report.value("published").toInt() == 3 && report.value("waypoints").toInt() == 2 &&
              report.value("request_to_settled_ms").isDouble() && report.value("domain_sequence_ms").isDouble() &&
              report.value("step_timings").toObject().value("step_latency").toObject().value("observed").toInt() == 3,
          "Saved report lost pose counts or timings");
    const auto slow = report.value("slow_steps").toObject();
    check(slow.value("observed_steps").toInt() == 3 && slow.value("steps").toArray().size() == 3 &&
              slow.value("omitted_timed_steps").toInt(-1) == 0, "Missing completed step diagnostics");
    const auto csvPath = reportBase + ".csv";
    check(window.exportPoseReport(csvPath), "Slow-step CSV export failed");
    const auto csv = readReport(csvPath);
    check(csv.startsWith("schema_version,run_status,") && csv.count('\n') == 4, "Expected three exported steps");
    const auto markdown = reportBase + ".md";
    check(window.exportPoseReport(markdown) && readReport(markdown).contains("| completed |"),
          "Markdown export lost the run summary");
    check(!window.exportPoseReport(reports.filePath("missing/report.json")), "Invalid destination reported success");
    check(!window.exportPoseReport(reportBase + ".txt"), "Unsupported report extension accepted");
    check(window.runSelectedPoseCut({}), "Prestart Stop fixture rejected");
    check(!window.exportPoseReport(reportPath) && readReport(reportPath) == reportBytes,
          "Busy report export replaced the previous file");
    stop->trigger();
    finishPreview(window);
    check(window.publishedPoseCount() == 0 && progress->value() == 0 &&
              window.statusBar()->currentMessage().contains("Cancelled"), "Prestart Stop published a sample");
    check(window.exportPoseReport(reportPath), "Immediate cancellation report unavailable");
    const auto cancelledBytes = readReport(reportPath);
    const auto cancelled = QJsonDocument::fromJson(cancelledBytes).object();
    check(cancelled.value("slow_steps").toObject().value("observed_steps").toInt(-1) == 0,
          "New cancelled run retained previous slow steps");
    check(cancelled.value("status") == "cancelled" && cancelled.value("published").toInt(-1) == 0 &&
              cancelled.value("sequence").isNull() && cancelled.value("counters").isNull() &&
              cancelled.value("domain_sequence_ms").isNull() && cancelled.value("request_to_settled_ms").isDouble(),
          "Cancellation timing or unstarted-domain fields are wrong");

    list->setCurrentRow(2);
    preview->trigger();
    stop->trigger();
    finishPreview(window);
    check(window.displayedMeshCount() == 7, "Stop replaced the published frame");
    check(window.artifactCount() == 4 && window.dataObjectCount() == 4, "Preview changed imported artifacts");
    check(window.spatialCameraMatrix() == userView, "Cancelled replacement reset the camera");
    preview->trigger();
    finishPreview(window);
    check(window.spatialCameraMatrix() == orbited, "Successful replacement did not fit the reloaded stock");
    check(progress->isHidden(), "Static load kept showing a previous pose run");
    check(window.exportPoseReport(reportPath) && readReport(reportPath) == cancelledBytes,
          "Static load changed the previous pose report");
    check(window.subdividePreview(1), "Prefix fixture subdivision rejected");
    finishPreview(window);
    list->setCurrentRow(3);
    const auto stopAfterFirst = QObject::connect(progress, &QProgressBar::valueChanged, &window, [&](int published)
    {
        if (published == 1)
            stop->trigger();
    });
    check(window.runSelectedPoseCut({}), "Mid-run Stop fixture rejected");
    finishPreview(window);
    QObject::disconnect(stopAfterFirst);
    check(window.publishedPoseCount() == 1 && progress->value() == 1 && progress->maximum() > 1 &&
              window.statusBar()->currentMessage().contains("Cancelled"), "Stop lost the published sample count");
    check(window.displayedMeshCount() == 7 && window.spatialPreviewError().isEmpty(),
          "Stop lost the cut made by the first sample");
    check(window.exportPoseReport(reportPath), "Partial pose report unavailable");
    const auto partial = QJsonDocument::fromJson(readReport(reportPath)).object();
    check(partial.value("status") == "cancelled" && partial.value("published").toInt() == 1 &&
              partial.value("counters").isObject(), "Partial run report lost the published cut");
    GAPoseCutSettings invalidSampling;
    invalidSampling.translationStep = 0;
    check(window.runSelectedPoseCut(invalidSampling), "Failed-run fixture did not reach Workbench validation");
    finishPreview(window);
    check(window.exportPoseReport(reportPath), "Failed pose report unavailable");
    const auto failed = QJsonDocument::fromJson(readReport(reportPath)).object();
    check(failed.value("status") == "failed" && !failed.value("message").toString().isEmpty() &&
              failed.value("sequence").isNull() && failed.value("counters").isNull() &&
              failed.value("sampling").toObject().value("translation_step").toDouble(-1) == 0,
          "Failed report lost the rejected settings or error");
    preview->trigger(); // Destroy the receiver with a pending wakeup.
#else
    check(!window.findChild<QAction*>("actionChangeTarget")->isEnabled(), "Disabled preview action is active");
    check(!window.findChild<QAction*>("actionRunRandomDemo") && !window.findChild<QAction*>("actionReplayRandomDemo") &&
              !window.findChild<QAction*>("actionExportRandomReplay"), "Random actions present without a preview");
    check(!window.findChild<QAction*>("actionGenerateHelicalMesh"), "Helix action present without preview");
    check(!window.findChild<QAction*>("actionExportDemoReport"), "Demo report action present without preview");
    check(!window.findChild<QAction*>("actionRunBunnyDemo"), "Bunny command present without preview");
    check(!window.findChild<QAction*>("actionRunSphereDemo"), "Sphere command present without preview");
    check(!window.findChild<QAction*>("actionRunPoseCut"), "Pose command present without a preview");
#endif
}
} // namespace

int main(int argc, char* argv[])
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication application(argc, argv);
    try
    {
        QTemporaryDir temporary;
        check(temporary.isValid(), "Temporary directory");
#ifdef GA_APP_SPATIAL_PREVIEW
        if (argc >= 3 && application.arguments().contains("--legacy-static-csv"))
        {
            checkLegacyStaticCsv(QString::fromUtf8(argv[1]), temporary.path());
            return 0;
        }
        if (argc >= 3 && application.arguments().contains("--keyboard-jog"))
        {
            checkJogInput();
            checkKeyboardCut(QString::fromUtf8(argv[1]), temporary.path(), application.arguments().contains("--native-preview"));
            return 0;
        }
        if (application.arguments().contains("--workflow-steps"))
        {
            checkWorkflowSteps(temporary.path(), application.arguments().contains("--native-preview"));
            return 0;
        }
        if (application.arguments().contains("--demo-report"))
        {
            checkDemoReport(temporary.path());
            return 0;
        }
        if (application.arguments().contains("--random-window"))
        {
            checkRandomMenu(temporary.path());
            return 0;
        }
        if (application.arguments().contains("--random-replay-file"))
        {
            checkRandomReplayFile(temporary.path());
            return 0;
        }
        if (application.arguments().contains("--bunny-window"))
        {
            checkBunnyEntry(temporary.path(), application.arguments().contains("--native-preview"));
            return 0;
        }
        if (application.arguments().contains("--sphere-window"))
        {
            checkSphereEntry(temporary.path(), application.arguments().contains("--native-preview"));
            return 0;
        }
#endif
        {
            geomart::GeometryArtistMain window;
            check(!window.initializeFileImport(temporary.path() + "/missing-plugin"),
                  "Nonexistent plugin unexpectedly loaded");
            auto* action = window.findChild<QAction*>("actionopen_file");
            check(action && !action->isEnabled(), "Missing plugin must disable Open");
            check(!window.fileImportError().isEmpty(), "Missing plugin needs a diagnostic");
            check(window.importFile("anything.obj").status == GAFileStatus::Unsupported, "Unavailable import status");
            check(window.dataObjectCount() == 0 && window.artifactCount() == 0, "Unavailable import published data");
        }
        if (argc >= 2)
        {
#ifdef GA_APP_SPATIAL_PREVIEW
            checkNonCuttingPlacement(QString::fromUtf8(argv[1]), temporary.path());
            checkHelicalEntry(QString::fromUtf8(argv[1]), temporary.path());
            checkPositionedExport(QString::fromUtf8(argv[1]), temporary.path());
            checkRepairEntry(QString::fromUtf8(argv[1]), temporary.path());
            checkSelfIntersectionRepair(QString::fromUtf8(argv[1]), temporary.path());
            checkRestoreStock(QString::fromUtf8(argv[1]), temporary.path());
            checkStockPlacement(QString::fromUtf8(argv[1]), temporary.path());
            checkMeshExport(QString::fromUtf8(argv[1]), temporary.path());
#endif
            // Repeat construction/import/destruction to exercise plugin ownership order.
            checkImport(QString::fromUtf8(argv[1]), temporary.path(), application.arguments().contains("--native-preview"));
            checkImport(QString::fromUtf8(argv[1]), temporary.path(), application.arguments().contains("--native-preview"));
        }
        std::cout << "Application import integration tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
