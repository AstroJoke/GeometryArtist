#include "GAQtMeshFrameAdapter.h"
#include "GAQtRhiMeshWidget.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QThread>
#include <iostream>
#include <stdexcept>

namespace
{
void require(bool value, const char* message)
{
    if (!value)
        throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    try
    {
        const QString backend = argc > 1 ? QString::fromLocal8Bit(argv[1]) : "auto";
        ga::render::RhiMeshWidget widget;
        require(!widget.setBackend("invalid"), "Invalid backend accepted");
        require(widget.setBackend(backend == "contracts" ? "null" : backend), "Backend selection failed");
        widget.resize(256, 256);
        auto geometry = std::make_shared<ga::render::MeshGeometry>();
        geometry->triangles = {
            {{-0.8f, -0.8f, 0}, {0, 0, 1}}, {{0.8f, -0.8f, 0}, {0, 0, 1}}, {{0, 0.8f, 0}, {0, 0, 1}}};
        ga::render::MeshFrame frame;
        frame.background = {0, 0, 0, 1};
        frame.meshes.push_back({1, geometry, {}, {1, 0, 0, 1}});
        widget.setFrame(frame);
        if (backend == "contracts")
        {
            QMatrix4x4 matrix;
            matrix.translate(3, 5, 7);
            matrix.rotate(37, 1, 2, 3);
            matrix.scale(2, 3, 4);
            const auto neutral = ga::render::qt::fromQt(matrix);
            require(neutral.elements[12] == 3 && neutral.elements[13] == 5 && neutral.elements[14] == 7,
                    "Matrix translation layout changed");
            require(ga::render::qt::toQt(neutral) == matrix, "Matrix roundtrip transposed data");
            const QColor color(17, 91, 203, 127);
            require(ga::render::qt::toQt(ga::render::qt::fromQt(color)) == color, "RGBA conversion lost components");
            ga::render::MeshFrameConsumer& consumer = widget;
            consumer.setFrame(frame);
            auto invalid = frame;
            invalid.meshes.push_back(invalid.meshes.front());
            bool rejected = false;
            try
            {
                widget.setFrame(invalid);
            }
            catch (const std::invalid_argument&)
            {
                rejected = true;
            }
            require(rejected, "Duplicate mesh IDs accepted");
            auto partial = std::make_shared<ga::render::MeshGeometry>(*geometry);
            partial->triangles.pop_back();
            invalid = frame;
            invalid.meshes[0].geometry = partial;
            rejected = false;
            try
            {
                widget.setFrame(invalid);
            }
            catch (const std::invalid_argument&)
            {
                rejected = true;
            }
            require(rejected, "Partial triangle accepted");
            invalid.meshes[0].geometry.reset();
            rejected = false;
            try
            {
                widget.setFrame(invalid);
            }
            catch (const std::invalid_argument&)
            {
                rejected = true;
            }
            require(rejected, "Missing snapshot accepted");
            std::cout << "Mesh frame contract checks passed\n";
            return 0;
        }
        int submitted = 0;
        QObject::connect(&widget, &QRhiWidget::frameSubmitted,
                         [&]
                         {
                             ++submitted;
                         });
        widget.show();
        auto awaitFrame = [&]
        {
            const int previous = submitted;
            widget.update();
            QElapsedTimer timer;
            timer.start();
            while (submitted == previous && widget.renderingError().isEmpty() && timer.elapsed() < 10000)
            {
                app.processEvents();
                QThread::msleep(1);
            }
            require(widget.renderingError().isEmpty(), qPrintable(widget.renderingError()));
            require(submitted > previous, "No frame submitted");
        };
        awaitFrame();
        require(widget.uploadedMeshCount() == 1, "Missing GPU mesh");
        if (backend != "null")
        {
            const auto pixels = widget.grabFramebuffer();
            require(!pixels.isNull(), "No GPU readback");
            const auto center = pixels.pixelColor(pixels.width() / 2, pixels.height() / 2);
            require(center.red() > 180 && center.green() < 30, "Triangle did not render red");
            if (argc > 2 && !QString::fromLocal8Bit(argv[2]).startsWith("--"))
                require(pixels.save(QString::fromLocal8Bit(argv[2])), "Cannot save smoke image");
        }
        // Side-facing normals distinguish the default and custom unlit shaders on GPU.
        auto sideFacing = std::make_shared<ga::render::MeshGeometry>(*geometry);
        for (auto& vertex : sideFacing->triangles)
        {
            vertex.normal[0] = 1;
            vertex.normal[2] = 0;
        }
        frame.meshes[0].geometry = sideFacing;
        widget.setFrame(frame);
        awaitFrame();
        if (backend != "null")
        {
            const auto pixels = widget.grabFramebuffer();
            const int red = pixels.pixelColor(pixels.width() / 2, pixels.height() / 2).red();
            require(app.arguments().contains("--unlit") ? red > 180 : (red > 30 && red < 90),
                    "Selected shader did not produce the expected lighting");
        }
        frame.meshes[0].geometry = geometry;
        // Color/matrix updates, line rendering, resize, geometry replacement and deletion.
        frame.meshes[0].color = {0, 1, 0, 1};
        widget.setFrame(frame);
        awaitFrame();
        if (backend != "null")
        {
            const auto pixels = widget.grabFramebuffer();
            require(pixels.pixelColor(pixels.width() / 2, pixels.height() / 2).green() > 180,
                    "Uniform update did not reach GPU");
        }
        // Multiple partition blocks reuse GPU buffers on redraw/color changes.
        constexpr std::size_t kBlockCount = 8;
        constexpr std::uint64_t kFirstBlockId = 100;
        auto before = widget.uploadStatistics();
        frame.meshes.clear();
        for (std::size_t i = 0; i < kBlockCount; ++i)
            frame.meshes.push_back({kFirstBlockId + i, geometry, {}, {0, 1, 0, 1}});
        widget.setFrame(frame);
        awaitFrame();
        auto uploaded = widget.uploadStatistics();
        require(uploaded.geometryUpdates - before.geometryUpdates == kBlockCount,
                "Partition meshes were not uploaded exactly once");
        require(uploaded.vertexBytes - before.vertexBytes ==
                    kBlockCount * geometry->triangles.size() * sizeof(ga::render::MeshVertex),
                "Unexpected partition upload volume");
        frame.meshes[0].color = {1, 0, 0, 1};
        frame.meshes[0].model.elements[12] = 0.1f;
        widget.setFrame(frame);
        awaitFrame();
        require(widget.uploadStatistics().geometryUpdates == uploaded.geometryUpdates,
                "Unchanged block geometry was reuploaded");
        frame.meshes[0].geometry = std::make_shared<ga::render::MeshGeometry>(*geometry);
        widget.setFrame(frame);
        awaitFrame();
        require(widget.uploadStatistics().geometryUpdates == uploaded.geometryUpdates + 1,
                "Changing one block reuploaded other blocks");
        frame.meshes[0].wireframe = frame.meshes[0].showNormals = true;
        widget.setFrame(frame);
        widget.resize(300, 200);
        awaitFrame();
        frame.meshes[0].geometry = std::make_shared<ga::render::MeshGeometry>(*geometry);
        widget.setFrame(frame);
        awaitFrame();
        frame.meshes.clear();
        widget.setFrame(frame);
        awaitFrame();
        require(widget.uploadedMeshCount() == 0, "Removed mesh retained GPU resources");
        std::cout << "Render smoke passed: " << widget.activeBackend().toStdString() << '\n';
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
