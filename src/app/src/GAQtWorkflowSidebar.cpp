#ifdef GA_APP_SPATIAL_PREVIEW
#include "GAQtWorkflowSidebar.h"
#include "geometry_artist_main.h"
#include "GASpatialPreviewSession.h"

#include <QButtonGroup>
#include <QLabel>
#include <QListWidget>
#include <QToolButton>
#include <QVBoxLayout>

GAQtWorkflowSidebar::GAQtWorkflowSidebar(GASpatialWorkflowStep initialStep, QAction* previewAction, QWidget* parent)
    : QWidget(parent)
{
    auto* panel = new QVBoxLayout(this);
    panel->addWidget(new QLabel(geomart::GeometryArtistMain::tr("Workflow"), this));
    auto* stepList = new QWidget(this);
    auto* rows = new QVBoxLayout(stepList);
    rows->setContentsMargins(0, 0, 0, 0);
    constexpr int StepSpacing = 2;
    rows->setSpacing(StepSpacing);
    stepList->setStyleSheet(QStringLiteral(
        "QToolButton { background: transparent; border: 0; border-left: 2px solid transparent; padding: 3px 8px; }"
        "QToolButton:enabled:hover { background: palette(midlight); }"
        "QToolButton:pressed, QToolButton:focus { background: palette(highlight); color: palette(highlighted-text); }"
        "QToolButton:checked { border-left-color: #ff9c56; }"));
    panel->addWidget(stepList);
    auto* steps = new QButtonGroup(stepList);
    const auto addStep = [&](GASpatialWorkflowStep step, const QString& label, const char* name)
    {
        auto* button = new QToolButton(stepList);
        button->setObjectName(name);
        button->setText(label);
        button->setCheckable(true);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        steps->addButton(button);
        button->setChecked(step == initialStep);
        rows->addWidget(button);
        connect(button, &QToolButton::clicked, this, [this, step] { Q_EMIT stepSelected(step); });
    };
    addStep(GASpatialWorkflowStep::Stock, geomart::GeometryArtistMain::tr("Stock"), "workflowStock");
    addStep(GASpatialWorkflowStep::Cutter, geomart::GeometryArtistMain::tr("Cutter"), "workflowCutter");
    addStep(GASpatialWorkflowStep::Toolpath, geomart::GeometryArtistMain::tr("Toolpath"), "workflowToolpath");
    addStep(GASpatialWorkflowStep::MachinedStock, geomart::GeometryArtistMain::tr("Machined Stock"), "workflowMachinedStock");
    panel->addWidget(new QLabel(geomart::GeometryArtistMain::tr("Input Meshes"), this));
    importedMeshes_ = new QListWidget(this);
    importedMeshes_->setObjectName("importedMeshList");
    panel->addWidget(importedMeshes_, 1);
    auto* previewStock = new QToolButton(this);
    previewStock->setDefaultAction(previewAction);
    panel->addWidget(previewStock);
}
#endif
