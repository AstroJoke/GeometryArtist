#include "GAQtHelicalMeshDialog.h"
#ifdef GA_APP_SPATIAL_PREVIEW
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <cmath>
#include <stdexcept>

namespace
{
constexpr int DialogWidth = 540;
constexpr int DialogHeight = 640;
constexpr int DecimalPlaces = 6;
constexpr double InitialRadius = .35;
constexpr double InitialLead = .2;
constexpr double InitialTurns = 3;
constexpr double MinimumLength = 0.000001;
constexpr double MaximumLength = 1'000'000;
constexpr std::size_t InteractiveVertexBudget = 100'000;
constexpr int MinimumSegments = 8;
constexpr qint64 ProfileByteBudget = 65'536;
constexpr auto InitialProfile = "radial,axial\n0,-0.03\n0.05,0\n0,0.03";
std::vector<ga::parametric::ProfilePoint> parseProfile(const QString& text)
{
    if (text.size() > ProfileByteBudget || text.toUtf8().size() > ProfileByteBudget)
        throw std::invalid_argument("Profile exceeds 64 KiB");
    std::vector<ga::parametric::ProfilePoint> result;
    bool first = true;
    for (const auto& raw : text.split('\n'))
    {
        const auto line = raw.trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        if (first && line == "radial,axial")
        {
            first = false;
            continue;
        }
        first = false;
        const auto fields = line.split(',');
        if (fields.size() != 2)
            throw std::invalid_argument("Each row needs radial,axial");
        bool a = false, b = false;
        const auto radial = fields[0].trimmed().toDouble(&a), axial = fields[1].trimmed().toDouble(&b);
        if (!a || !b || !std::isfinite(radial) || !std::isfinite(axial))
            throw std::invalid_argument("Profile coordinates must be finite numbers");
        result.push_back({radial, axial});
        if (result.size() > ga::parametric::kDefaultMaxProfileVertices)
            throw std::invalid_argument("Too many profile points");
    }
    return result;
}
} // namespace
std::optional<GAHelicalMeshRequest> gaRequestHelicalMesh(QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Generate helical mesh"));
    dialog.setObjectName("helicalMeshDialog");
    dialog.resize(DialogWidth, DialogHeight);
    QVBoxLayout layout(&dialog);
    QLabel note(QObject::tr("Closed radial/axial profile, +Y helix axis, mesh units.\n"
                            "Adds a validated mesh to the list; the current stock stays unchanged.\n"
                            "Select it for a difference or sampled pose cut. This is not a live cutting trajectory."));
    note.setWordWrap(true);
    layout.addWidget(&note);
    QFormLayout form;
    layout.addLayout(&form);
    auto scalar = [&](const char* name, const char* label, double initial, double minimum)
    {
        auto* spin = new QDoubleSpinBox(&dialog);
        spin->setObjectName(name);
        spin->setDecimals(DecimalPlaces);
        spin->setRange(minimum, MaximumLength);
        spin->setValue(initial);
        form.addRow(QObject::tr(label), spin);
        return spin;
    };
    auto* radius = scalar("helixRadius", "Reference radius", InitialRadius, MinimumLength);
    auto* lead = scalar("helixLead", "Lead per revolution", InitialLead, MinimumLength);
    auto* turns = scalar("helixTurns", "Turns", InitialTurns, MinimumLength);
    auto* offset = scalar("helixStartY", "Axial offset (Y)", 0, -MaximumLength);
    auto* chord =
        scalar("helixChord", "Rail chord error (0 = fixed sampling)", ga::parametric::kDefaultRailChordError, 0);
    QSpinBox segments;
    segments.setObjectName("helixSamples");
    segments.setRange(MinimumSegments, static_cast<int>(InteractiveVertexBudget));
    segments.setValue(static_cast<int>(ga::parametric::kDefaultSegmentsPerTurn));
    form.addRow(QObject::tr("Minimum segments / turn"), &segments);
    QComboBox hand;
    hand.setObjectName("helixHand");
    hand.addItems({QObject::tr("Right"), QObject::tr("Left")});
    form.addRow(QObject::tr("Hand"), &hand);
    QPlainTextEdit profile;
    profile.setObjectName("helixProfile");
    profile.setPlainText(InitialProfile);
    form.addRow(QObject::tr("Closed profile"), &profile);
    QPushButton load(QObject::tr("Load profile CSV..."));
    form.addRow(&load);
    QLabel error;
    error.setObjectName("helixInputError");
    error.setWordWrap(true);
    layout.addWidget(&error);
    QObject::connect(&load, &QPushButton::clicked, &dialog,
                     [&]
                     {
                         const auto path =
                             QFileDialog::getOpenFileName(&dialog, QObject::tr("Profile CSV"), {}, "CSV (*.csv)");
                         if (path.isEmpty())
                             return;
                         QFile file(path);
                         if (!file.open(QIODevice::ReadOnly))
                         {
                             error.setText(file.errorString());
                             return;
                         }
                         const auto bytes = file.read(ProfileByteBudget + 1);
                         if (file.error() != QFileDevice::NoError || bytes.size() > ProfileByteBudget || !file.atEnd())
                         {
                             error.setText(QObject::tr("Cannot read profile within the 64 KiB budget."));
                             return;
                         }
                         profile.setPlainText(QString::fromUtf8(bytes));
                         error.clear();
                     });
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText(QObject::tr("Generate"));
    buttons.button(QDialogButtonBox::Ok)->setObjectName("helixGenerate");
    layout.addWidget(&buttons);
    std::optional<GAHelicalMeshRequest> result;
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog,
                     [&]
                     {
                         try
                         {
                             GAHelicalMeshRequest request;
                             request.profile = parseProfile(profile.toPlainText());
                             request.parameters.radius = radius->value();
                             request.parameters.lead = lead->value();
                             request.parameters.turns = turns->value();
                             request.parameters.maxRailChordError = chord->value();
                             request.parameters.maxVertices = InteractiveVertexBudget;
                             request.parameters.segmentsPerTurn = static_cast<std::size_t>(segments.value());
                             request.parameters.hand = hand.currentIndex() == 0 ? ga::parametric::HelixHand::Right
                                                                                : ga::parametric::HelixHand::Left;
                             request.axialOffset = offset->value();
                             result = std::move(request);
                             dialog.accept();
                         }
                         catch (const std::exception& e)
                         {
                             error.setText(QString::fromUtf8(e.what()));
                         }
                     });
    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    return result;
}
#endif
