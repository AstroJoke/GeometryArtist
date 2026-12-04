#include "GAQtRhiRenderWindow.h"
#include "GAQtRhiWindowAssembly.h"
#include "GARenderFrameSession.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QThread>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
constexpr int kWindowSize = 128;
void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
void until(const std::function<bool()>& predicate)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < 8000)
    {
        QCoreApplication::processEvents();
        QThread::msleep(2);
    }
    check(predicate(), "Timed out waiting for window rendering");
}
ga::render::MeshFrame triangle()
{
    ga::render::MeshFrame frame;
    frame.background = {0, 0, 0, 1};
    auto geometry = std::make_shared<ga::render::MeshGeometry>();
    geometry->triangles = {{{-.8f, -.8f, 0}, {}}, {{.8f, -.8f, 0}, {}}, {{0, .8f, 0}, {}}};
    ga::render::MeshDraw draw;
    draw.id = 1;
    draw.geometry = geometry;
    draw.color = {1, 0, 0, 1};
    frame.meshes.push_back(draw);
    return frame;
}
void contracts()
{
    GAQtRhiRenderWindow window(GARenderBackend::Metal);
    auto normals = triangle();
    normals.meshes[0].showNormals = true;
    window.setFrame(normals);
    check(window.submittedFrames() == 0 && window.lastImage().isNull(), "Hidden window must not initialize GPU");
    auto colored = triangle();
    colored.meshes[0].normalColors = true;
    window.setFrame(colored);
    check(window.submittedFrames() == 0, "Colored hidden window initialized GPU");
    GAQtRhiWindowAssembly backend(window, GARenderBackend::Metal);
    check((static_cast<std::uint64_t>(backend.capabilities()) &
           static_cast<std::uint64_t>(GARenderCapability::Offscreen)) == 0,
          "Native window must not claim Offscreen surface capability");
    GARenderFrameSession session(backend);
    GANativeRenderSurface nullSurface;
    nullSurface.width = nullSurface.height = 32;
    check(session.start(nullSurface) == GARenderResult::InvalidArgument, "Native handles required");
}
void gpu(GARenderBackend backend, const char* output)
{
    GAQtRhiRenderWindow captured(backend, true);
    captured.resize(kWindowSize, kWindowSize);
    captured.setFrame(triangle());
    captured.show();
    until(
        [&]
        {
            return captured.submittedFrames() > 0 || !captured.renderingError().isEmpty();
        });
    if (!captured.renderingError().isEmpty())
        throw std::runtime_error(captured.renderingError().toStdString());
    auto image = captured.lastImage();
    auto center = image.pixelColor(image.width() / 2, image.height() / 2);
    check(center.red() > 250 && center.green() < 3 && center.blue() < 3, "Swapchain triangle center must be red");
    check(image.pixelColor(0, 0).red() == 0, "Swapchain clear pixel");
    check(image.save(QString::fromUtf8(output)), "Save swapchain evidence");
    auto before = captured.submittedFrames();
    auto frame = triangle();
    frame.meshes[0].color = {0, 1, 0, 1};
    captured.setFrame(frame);
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty(), "Color frame error");
    image = captured.lastImage();
    check(image.pixelColor(image.width() / 2, image.height() / 2).green() > 250, "Swapchain uniform update");
    auto normalGeometry = std::make_shared<ga::render::MeshGeometry>(*frame.meshes[0].geometry);
    for (auto& vertex : normalGeometry->triangles)
        vertex.normal[1] = 3;
    frame.meshes[0].geometry = normalGeometry;
    frame.meshes[0].showNormals = true;
    const auto withoutNormals = captured.lastImage();
    before = captured.submittedFrames();
    captured.setFrame(frame);
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty(), "Normal-vector frame error");
    const auto withNormals = captured.lastImage();
    int extraPixels = 0;
    for (int y = 0; y < withNormals.height(); ++y)
        for (int x = 0; x < withNormals.width(); ++x)
            if (withoutNormals.pixelColor(x, y).green() < 3 && withNormals.pixelColor(x, y).green() > 250)
                ++extraPixels;
    check(extraPixels >= 2, "Normal vectors must add visible pixels outside the solid");
    check(withNormals.save(QString::fromUtf8(output) + ".normals.png"), "Save normal-vector evidence");
    frame.meshes[0].normalColors = true;
    before = captured.submittedFrames();
    captured.setFrame(frame);
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty(), "Native normal-color frame error");
    const auto normalColor = captured.lastImage().pixelColor(withNormals.width() / 2, withNormals.height() / 2);
    check(normalColor.red() >= 126 && normalColor.red() <= 129 && normalColor.green() > 250 &&
              normalColor.blue() >= 126 && normalColor.blue() <= 129,
          "Native world +Y normal color");
    frame.meshes[0].normalColors = false;
    frame.meshes[0].showNormals = false;
    before = captured.submittedFrames();
    captured.setFrame(frame);
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty() && captured.lastImage() == withoutNormals,
          "Normal toggle did not restore original solid pixels");
    // Changing light uniforms must repaint without replacing the scene snapshot.
    captured.setShading(GARenderShading::DirectionalLambert, {{0, -1, 0}, .2f, .8f});
    before = captured.submittedFrames();
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty(), "Native Lambert frame");
    const auto lit = captured.lastImage().pixelColor(withNormals.width() / 2, withNormals.height() / 2);
    check(lit.green() >= 49 && lit.green() <= 53 && lit.red() < 3, "Native back-facing ambient pixel");
    captured.setShading(GARenderShading::Unlit);
    before = captured.submittedFrames();
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty() && captured.lastImage() == withoutNormals, "Unlit restore after light");
    auto grouped = triangle();
    auto peer = grouped.meshes[0];
    peer.id = 2;
    peer.batchGroup = 1;
    grouped.meshes[0].batchGroup = 1;
    grouped.meshes.push_back(peer);
    captured.setFrame(grouped);
    captured.setBatchPolicy({true, 32, 4096});
    before = captured.submittedFrames();
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty() && captured.batchStatistics().batchPages == 1 &&
              captured.batchStatistics().drawItems == 1,
          "Native batching not active");
    captured.setBatchPolicy({});
    before = captured.submittedFrames();
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty() && captured.batchStatistics().drawItems == 2, "Native batch disable");
    before = captured.submittedFrames();
    captured.resize(kWindowSize * 2, kWindowSize);
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty(), "Swapchain resize error");
    check(captured.lastImage().width() == qRound(captured.width() * captured.devicePixelRatio()),
          "Physical pixel resize");
    before = captured.submittedFrames();
    captured.setFrame({});
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty(), "Empty swapchain frame");
    captured.hide();
    captured.destroy(); // Surface event must drain and detach before the handle disappears.
    before = captured.submittedFrames();
    captured.setFrame(triangle());
    captured.show();
    until(
        [&]
        {
            return captured.submittedFrames() > before || !captured.renderingError().isEmpty();
        });
    check(captured.renderingError().isEmpty(), "Surface recreation error");
    captured.hide();

    GAQtRhiRenderWindow asynchronous(backend);
    asynchronous.resize(kWindowSize, kWindowSize);
    asynchronous.setBatchPolicy({true, 32, 4096});
    asynchronous.setFrame(triangle());
    asynchronous.show();
    until(
        [&]
        {
            return asynchronous.submittedFrames() > 0 || !asynchronous.renderingError().isEmpty();
        });
    check(asynchronous.renderingError().isEmpty(), "Asynchronous start");
    // Several slot cycles replace/remove meshes while previous submissions are in flight.
    for (int i = 0; i < 36; ++i)
    {
        before = asynchronous.submittedFrames();
        auto next = i % 3 ? triangle() : ga::render::MeshFrame{};
        if (!next.meshes.empty())
        {
            next.meshes[0].model.elements[12] = (i % 5) * .05f;
            next.meshes[0].showNormals = i % 2;
            next.meshes[0].batchGroup = 1;
            auto sibling = next.meshes[0];
            sibling.id = 2;
            next.meshes.push_back(sibling);
        }
        asynchronous.setFrame(std::move(next));
        until(
            [&]
            {
                return asynchronous.submittedFrames() > before || !asynchronous.renderingError().isEmpty();
            });
        check(asynchronous.renderingError().isEmpty(), "In-flight resource lifetime");
        check(asynchronous.batchStatistics().batchPages == (i % 3 && i % 2 == 0 ? 1u : 0u),
              "In-flight batch/fallback transition");
        check(asynchronous.lastImage().isNull(), "Ordinary presentation must not read back pixels");
    }
    asynchronous.hide();
    asynchronous.destroy();
}
} // namespace
int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    try
    {
        contracts();
        if (argc > 1 && std::string(argv[1]) != "contracts")
        {
            const std::string api = argv[1];
            check(api == "metal" || api == "opengl" || api == "vulkan", "Unknown backend");
            gpu(api == "metal"    ? GARenderBackend::Metal
                : api == "opengl" ? GARenderBackend::OpenGL
                                  : GARenderBackend::Vulkan,
                argc > 2 ? argv[2] : "window.png");
        }
        std::cout << "GA RHI window checks passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
