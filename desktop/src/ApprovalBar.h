#pragma once

#include "ToolPolicy.h"

#include <QFrame>

class QLabel;
class QPushButton;
class QTextBrowser;
class QToolButton;

// Non-modal strip docked above the input row. Shows the current approval
// request and emits exactly one decision or dismissal per interaction.
class ApprovalBar : public QFrame {
    Q_OBJECT
public:
    explicit ApprovalBar(QWidget *parent = nullptr);

    void showRequest(const ApprovalRequest &request, int index, int total);
    void clear();
    bool isShowing() const;

signals:
    void decided(ApprovalKind kind);
    void dismissed();

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    void emitDecision(ApprovalKind kind);
    void updateTargetLabel();
    void applyPreviewExpansion();

    ApprovalRequest m_request;
    bool m_showing = false;

    QLabel *m_headerLabel = nullptr;
    QLabel *m_toolLabel = nullptr;
    QLabel *m_counterLabel = nullptr;
    QLabel *m_intentLabel = nullptr;
    QLabel *m_targetLabel = nullptr;
    QLabel *m_reasonLabel = nullptr;
    QTextBrowser *m_preview = nullptr;
    QToolButton *m_previewToggle = nullptr;
    QToolButton *m_argumentsToggle = nullptr;
    QTextBrowser *m_arguments = nullptr;
    QPushButton *m_denyButton = nullptr;
    QPushButton *m_onceButton = nullptr;
    QPushButton *m_turnButton = nullptr;
    QPushButton *m_chatButton = nullptr;
    QPushButton *m_alwaysButton = nullptr;
};
