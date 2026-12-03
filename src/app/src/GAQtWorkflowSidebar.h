#pragma once
#ifdef GA_APP_SPATIAL_PREVIEW
#include <QWidget>

class QAction;
class QListWidget;
enum class GASpatialWorkflowStep;

class GAQtWorkflowSidebar : public QWidget
{
    Q_OBJECT
public:
    GAQtWorkflowSidebar(GASpatialWorkflowStep initialStep, QAction* previewStock, QWidget* parent);
    QListWidget* importedMeshes() const { return importedMeshes_; }

Q_SIGNALS:
    void stepSelected(GASpatialWorkflowStep step);

private:
    QListWidget* importedMeshes_ = nullptr;
};
#endif
