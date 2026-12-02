#include "GAQtMeshRepairDialog.h"
#ifdef GA_APP_SPATIAL_PREVIEW
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
std::optional<GAMeshInputRepairOptions> gaRequestMeshRepair(QWidget* parent, bool forExport)
{
    GAMeshInputRepairOptions options;
    QDialog dialog(parent);
    dialog.setObjectName("meshRepairDialog");
    dialog.setWindowTitle(forExport ? QObject::tr("Repair unified mesh for export") : QObject::tr("Repair selected mesh"));
    QFormLayout form(&dialog);
    auto* text = new QLabel(
        QObject::tr("Repair creates a separate mesh. Vertex splitting changes topology and hole filling adds surfaces."),
        &dialog);
    text->setWordWrap(true);
    form.addRow(text);
    const auto toggle = [&](const char* name, const QString& label, bool checked)
    {
        auto* c = new QCheckBox(label, &dialog);
        c->setObjectName(name);
        c->setChecked(checked);
        form.addRow(c);
        return c;
    };
    auto* merge =
        toggle("repairMerge", QObject::tr("Merge exactly coincident vertices"), options.mergeCoincidentVertices);
    auto* degenerate =
        toggle("repairDegenerate", QObject::tr("Remove zero-area triangles"), options.removeDegenerateTriangles);
    auto* duplicate =
        toggle("repairDuplicate", QObject::tr("Remove duplicate triangles"), options.removeDuplicateTriangles);
    auto* orient = toggle("repairOrient", QObject::tr("Orient shells, including cavities"), options.orientSolid);
    auto* split = toggle("repairSplit", QObject::tr("Allow non-manifold vertex splitting (changes topology)"),
                         options.splitNonManifoldVertices);
    auto* stitch = toggle("repairStitch", QObject::tr("Stitch exactly matching border edges"), options.stitchBorders);
    QObject::connect(orient, &QCheckBox::toggled, split, &QWidget::setEnabled);
    auto* self =
        toggle("repairSelfIntersections", QObject::tr("Repair self-intersections (may substantially change shape)"),
               options.repairSelfIntersections);
    auto* iterations = new QSpinBox(&dialog);
    iterations->setObjectName("repairSelfIntersectionIterations");
    iterations->setRange(1, static_cast<int>(GAMeshInputRepairOptions::MaximumSelfIntersectionIterations));
    iterations->setValue(static_cast<int>(options.maximumSelfIntersectionIterations));
    iterations->setEnabled(self->isChecked());
    form.addRow(QObject::tr("Maximum self-intersection repair iterations"), iterations);
    QObject::connect(self, &QCheckBox::toggled, iterations, &QWidget::setEnabled);
    auto* planar = toggle("repairPlanar", QObject::tr("Rebuild exactly coplanar patches (validate unchanged solid)"),
                          options.remeshPlanarPatches);
    auto* fill = toggle("repairFillHoles", QObject::tr("Fill boundary holes (adds geometry)"), options.fillHoles);
    auto* edges = new QSpinBox(&dialog);
    edges->setObjectName("repairHoleEdges");
    constexpr int MinimumHoleEdges = 3, MaximumUiHoleEdges = 1024, MaximumUiHoles = 1024;
    edges->setRange(MinimumHoleEdges, MaximumUiHoleEdges);
    edges->setValue(static_cast<int>(options.maximumHoleEdges));
    form.addRow(QObject::tr("Maximum edges per hole"), edges);
    auto* holes = new QSpinBox(&dialog);
    holes->setObjectName("repairHoleCount");
    holes->setRange(1, MaximumUiHoles);
    holes->setValue(static_cast<int>(options.maximumHoles));
    form.addRow(QObject::tr("Maximum holes"), holes);
    edges->setEnabled(false);
    holes->setEnabled(false);
    QObject::connect(fill, &QCheckBox::toggled, edges, &QWidget::setEnabled);
    QObject::connect(fill, &QCheckBox::toggled, holes, &QWidget::setEnabled);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form.addRow(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    options.mergeCoincidentVertices = merge->isChecked();
    options.removeDegenerateTriangles = degenerate->isChecked();
    options.removeDuplicateTriangles = duplicate->isChecked();
    options.orientSolid = orient->isChecked();
    options.splitNonManifoldVertices = orient->isChecked() && split->isChecked();
    options.stitchBorders = stitch->isChecked();
    options.repairSelfIntersections = self->isChecked();
    options.maximumSelfIntersectionIterations = iterations->value();
    options.fillHoles = fill->isChecked();
    options.remeshPlanarPatches = planar->isChecked();
    options.maximumHoleEdges = edges->value();
    options.maximumHoles = holes->value();
    return options;
}
#endif
