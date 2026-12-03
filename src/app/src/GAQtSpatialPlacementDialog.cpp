#include "GAQtSpatialPlacementDialog.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QObject>
#include <QVBoxLayout>
#include <numbers>

namespace
{
constexpr double MaximumUiTranslation = 1e9;
constexpr double HalfTurnDegrees = 180.0;
constexpr int InputDecimals = 6;
constexpr int DefaultRotationAxis = 2;
constexpr double DegreesPerRadian = HalfTurnDegrees / std::numbers::pi;
} // namespace
std::optional<GASpatialPlacementSettings> gaRequestSpatialPlacement(QWidget* parent, bool stock)
{
    QDialog dialog(parent);
    dialog.setObjectName("spatialPlacementDialog");
    dialog.setWindowTitle(stock ? QObject::tr("Absolute stock placement") : QObject::tr("Absolute operand placement (no cutting)"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* note =
        new QLabel(QObject::tr("Enter an absolute pose in scene coordinates. "
                               "The translation places the mesh origin. "
                               "Rotation is about that origin. Lengths use mesh units."),
                   &dialog);
    if (stock)
        note->setText(QObject::tr("Enter the absolute stock pose in scene coordinates. The translation places the "
                                  "stock origin. Rotation is about that origin. Lengths use mesh units."));
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* form = new QFormLayout;
    layout->addLayout(form);
    const auto spin = [&](const char* name, const QString& label, double min, double max, double value)
    {
        auto* input = new QDoubleSpinBox(&dialog);
        input->setObjectName(name);
        input->setDecimals(InputDecimals);
        input->setRange(min, max);
        input->setValue(value);
        form->addRow(label, input);
        return input;
    };
    const GASpatialPlacementSettings defaults;
    auto* x = spin("poseTranslationX", QObject::tr("Translation X"), -MaximumUiTranslation, MaximumUiTranslation,
                   defaults.translation[0]);
    auto* y = spin("poseTranslationY", QObject::tr("Translation Y"), -MaximumUiTranslation, MaximumUiTranslation,
                   defaults.translation[1]);
    auto* z = spin("poseTranslationZ", QObject::tr("Translation Z"), -MaximumUiTranslation, MaximumUiTranslation,
                   defaults.translation[2]);
    auto* axis = new QComboBox(&dialog);
    axis->setObjectName("poseRotationAxis");
    axis->addItems({"X", "Y", "Z"});
    axis->setCurrentIndex(DefaultRotationAxis);
    form->addRow(QObject::tr("Rotation axis in scene"), axis);
    auto* angle = spin("poseAngle", QObject::tr("Rotation (degrees)"), -HalfTurnDegrees, HalfTurnDegrees,
                       defaults.rotationRadians * DegreesPerRadian);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    GASpatialPlacementSettings result;
    result.translation = {x->value(), y->value(), z->value()};
    result.axis = {};
    result.axis.at(static_cast<std::size_t>(axis->currentIndex())) = 1;
    result.rotationRadians = angle->value() / DegreesPerRadian;
    return result;
}
