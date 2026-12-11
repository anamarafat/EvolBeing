// Python headers must precede Qt headers (Qt defines slots).
#include <pybind11/embed.h>
#include "Gui2DWindow.hpp"
#include <QFileDialog>
#include <QMessageBox>
#include <QTextEdit>
#include <QJsonDocument>
#include <QJsonArray>
#include <cmath>
#include <stdexcept>
namespace py = pybind11;

void Gui2DWindow::recordScript(const QString& command)
{
    if (!scriptFile_.isOpen() || replayingScript_) return;
    const auto bytes = (command + "\n").toUtf8();
    if (scriptFile_.write(bytes) != bytes.size() || !scriptFile_.flush()) {
        scriptFile_.close();
        outputText_->append("Script recording stopped: write failed.");
    }
}

void Gui2DWindow::startScriptRecording()
{
    if (scriptFile_.isOpen() || replayingScript_) return;
    const auto path = QFileDialog::getSaveFileName(this, "Save Script", {}, "Python (*.py)");
    if (path.isEmpty()) return;
    scriptFile_.setFileName(path);
    if (!scriptFile_.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, "Save Script", "Cannot open script file.");
        return;
    }
    recordScript("# EvolBeing journal v1 - execute using File > Load Script\nimport evolbeing as eb");
    recordScript("eb.set_target_cell_size(" + QString::number(computeMesh_.targetCellSize(), 'g', 17) + ")");
    outputText_->append("Recording script: " + path.toHtmlEscaped());
}

void Gui2DWindow::stopScriptRecording()
{
    if (!scriptFile_.isOpen()) return;
    scriptFile_.close();
    outputText_->append("Script recording stopped.");
}

void Gui2DWindow::loadScript()
{
    if (replayingScript_ || scriptFile_.isOpen()) {
        QMessageBox::warning(this, "Load Script", "Stop recording before replay.");
        return;
    }
    const auto path = QFileDialog::getOpenFileName(this, "Load Script", {}, "Python (*.py)");
    if (path.isEmpty()) return;
    if (QMessageBox::question(this, "Execute Python", "Run this trusted Python script? Python has full access to your files. Replay clears existing region seeds and may replace geometry.") != QMessageBox::Yes) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Load Script", "Cannot read script.");
        return;
    }
    replayingScript_ = true;
    try {
        // One interpreter per replay; all bindings are destroyed before interpreter shutdown.
        py::scoped_interpreter interpreter{};
        try {
            auto module = py::module_::import("types").attr("ModuleType")("evolbeing");
            module.attr("load_geometry") = py::cpp_function([this](const std::string& path) {
                if (!loadGeometryFile(QString::fromStdString(path), false)) throw std::runtime_error("Load geometry failed");
            });
            module.attr("save_geometry") = py::cpp_function([this](const std::string& path) {
                if (!saveGeometryFile(QString::fromStdString(path))) throw std::runtime_error("Save geometry failed");
            });
            module.attr("finalize_geometry") = py::cpp_function([this]() {
                finalizeGeometryForWorkflow();
                if (!geometryFinalized_) throw std::runtime_error("Finalize geometry failed");
            });
            module.attr("create_region") = py::cpp_function([this](const std::string& name, double x, double y, int type) {
                addScriptRegion(QString::fromStdString(name), x, y, type);
            }, py::arg("name"), py::arg("x"), py::arg("y"), py::arg("region_type"));
            module.attr("set_target_cell_size") = py::cpp_function([this](double size) {
                if (!std::isfinite(size) || size <= 0) throw std::invalid_argument("Invalid cell size");
                computeMesh_.setTargetCellSize(size);
            });
            module.attr("compute_mesh") = py::cpp_function([this]() {
                if (!geometryFinalized_ || computeMesh_.regionSeeds().empty()) throw std::runtime_error("Finalize geometry and create regions first");
                generate_compute_mesh();
            });
            py::module_::import("sys").attr("modules")["evolbeing"] = module;
            clearRegionHighlight();
            computeMesh_.regionSeeds().clear();
            computeMesh_.clear();
            invalidateCellClassification();
            refreshRegionsTree();
            updateGenerateMeshAction();
            auto globals = py::dict();
            globals["__name__"] = "__main__";
            globals["__file__"] = path.toStdString();
            auto source = file.readAll();
            py::exec(py::str(source.constData(), static_cast<size_t>(source.size())), globals);
            outputText_->append("Script completed.");
        } catch (const std::exception& e) {
            outputText_->append(QString("Script stopped: %1").arg(QString::fromUtf8(e.what()).toHtmlEscaped()));
        }
    } catch (const std::exception& e) {
        outputText_->append(QString("Python initialization failed: %1").arg(QString::fromUtf8(e.what()).toHtmlEscaped()));
    }
    replayingScript_ = false;
}
