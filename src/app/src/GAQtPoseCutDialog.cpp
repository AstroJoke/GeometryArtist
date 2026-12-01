#include "GAQtPoseCutDialog.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QObject>
#include <QVBoxLayout>

namespace
{
constexpr double MaximumUiTranslation = 1e9;
constexpr double MinimumUiStep = 1e-6;
constexpr double HalfTurnDegrees = 180.0;
constexpr int InputDecimals = 6;
constexpr double DegreesPerRadian = HalfTurnDegrees / std::numbers::pi;
} // namespace
std::optional<GAPoseCutSettings> gaRequestPoseCut(QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setObjectName("poseCutDialog");
    dialog.setWindowTitle(QObject::tr("Sampled pose cut"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* note =
        new QLabel(QObject::tr("Cuts the initial pose, then samples translation and shortest-arc rotation. "
                               "Rotation is about the imported mesh origin. Lengths use mesh units. "
                               "Material may remain between samples."),
                   &dialog);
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
    const GAPoseCutSettings defaults;
    auto* x = spin("poseTranslationX", QObject::tr("End translation X"), -MaximumUiTranslation, MaximumUiTranslation,
                   defaults.translation[0]);
    auto* y = spin("poseTranslationY", QObject::tr("End translation Y"), -MaximumUiTranslation, MaximumUiTranslation,
                   defaults.translation[1]);
    auto* z = spin("poseTranslationZ", QObject::tr("End translation Z"), -MaximumUiTranslation, MaximumUiTranslation,
                   defaults.translation[2]);
    auto* axis = new QComboBox(&dialog);
    axis->setObjectName("poseRotationAxis");
    axis->addItems({"X", "Y", "Z"});
    axis->setCurrentIndex(2);
    form->addRow(QObject::tr("Rotation axis in scene"), axis);
    auto* angle = spin("poseAngle", QObject::tr("End rotation (degrees)"), -HalfTurnDegrees, HalfTurnDegrees,
                       defaults.rotationRadians * DegreesPerRadian);
    auto* translationStep = spin("poseTranslationStep", QObject::tr("Maximum translation step"), MinimumUiStep,
                                 MaximumUiTranslation, defaults.translationStep);
    auto* rotationStep = spin("poseRotationStep", QObject::tr("Maximum rotation step (degrees)"), MinimumUiStep,
                              HalfTurnDegrees, defaults.rotationStepRadians * DegreesPerRadian);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    GAPoseCutSettings result;
    result.translation = {x->value(), y->value(), z->value()};
    result.axis = {};
    result.axis.at(static_cast<std::size_t>(axis->currentIndex())) = 1;
    result.rotationRadians = angle->value() / DegreesPerRadian;
    result.translationStep = translationStep->value();
    result.rotationStepRadians = rotationStep->value() / DegreesPerRadian;
    return result;
}
