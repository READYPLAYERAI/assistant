#include "ApprovalBar.h"

#include <KColorScheme>

#include <QFont>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QPalette>
#include <QPushButton>
#include <QStyle>
#include <QTextBrowser>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

void setWindowText(QWidget *widget, const QColor &color)
{
    QPalette palette = widget->palette();
    palette.setColor(QPalette::Active, QPalette::WindowText, color);
    palette.setColor(QPalette::Inactive, QPalette::WindowText, color);
    widget->setPalette(palette);
}

void setButtonText(QWidget *widget, const QColor &color)
{
    QPalette palette = widget->palette();
    palette.setColor(QPalette::Active, QPalette::ButtonText, color);
    palette.setColor(QPalette::Inactive, QPalette::ButtonText, color);
    widget->setPalette(palette);
}

} // namespace

ApprovalBar::ApprovalBar(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("approvalBar"));
    setFrameShape(QFrame::StyledPanel);
    setFrameShadow(QFrame::Raised);
    setAutoFillBackground(true);
    hide();

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(12, 8, 12, 8);
    outer->setSpacing(6);

    const QColor warning = KColorScheme(QPalette::Active, KColorScheme::View)
                               .foreground(KColorScheme::NegativeText)
                               .color();
    QColor dim = palette().color(QPalette::Active, QPalette::PlaceholderText);
    if (!dim.isValid())
        dim = palette().color(QPalette::Disabled, QPalette::Text);

    // Header row
    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(6);

    auto *iconLabel = new QLabel(this);
    iconLabel->setObjectName(QStringLiteral("warningIcon"));
    iconLabel->setPixmap(
        QIcon::fromTheme(QStringLiteral("dialog-warning"),
                         style()->standardIcon(QStyle::SP_MessageBoxWarning))
            .pixmap(16, 16));
    iconLabel->setFixedSize(16, 16);

    m_headerLabel = new QLabel(tr("Approval required"), this);
    m_headerLabel->setObjectName(QStringLiteral("approvalHeader"));
    {
        QFont f = m_headerLabel->font();
        f.setBold(true);
        m_headerLabel->setFont(f);
    }

    m_toolLabel = new QLabel(this);
    m_toolLabel->setObjectName(QStringLiteral("toolLabel"));
    m_toolLabel->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    m_counterLabel = new QLabel(this);
    m_counterLabel->setObjectName(QStringLiteral("counterLabel"));
    setWindowText(m_counterLabel, dim);

    m_argumentsToggle = new QToolButton(this);
    m_argumentsToggle->setObjectName(QStringLiteral("argumentsToggle"));
    m_argumentsToggle->setText(tr("Arguments (JSON)"));
    m_argumentsToggle->setCheckable(true);
    m_argumentsToggle->setArrowType(Qt::RightArrow);
    m_argumentsToggle->setAutoRaise(true);
    m_argumentsToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    header->addWidget(iconLabel);
    header->addWidget(m_headerLabel);
    header->addWidget(m_toolLabel);
    header->addSpacing(2);
    header->addWidget(m_counterLabel);
    header->addStretch(1);
    header->addWidget(m_argumentsToggle);
    outer->addLayout(header);

    m_intentLabel = new QLabel(this);
    m_intentLabel->setObjectName(QStringLiteral("intentLabel"));
    m_intentLabel->setWordWrap(true);
    {
        QFont f = m_intentLabel->font();
        f.setBold(true);
        m_intentLabel->setFont(f);
    }
    setWindowText(m_intentLabel, warning);
    outer->addWidget(m_intentLabel);

    m_targetLabel = new QLabel(this);
    m_targetLabel->setObjectName(QStringLiteral("targetLabel"));
    m_targetLabel->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_targetLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_targetLabel->setWordWrap(false);
    m_targetLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    outer->addWidget(m_targetLabel);

    m_reasonLabel = new QLabel(this);
    m_reasonLabel->setObjectName(QStringLiteral("reasonLabel"));
    m_reasonLabel->setWordWrap(true);
    setWindowText(m_reasonLabel, dim);
    outer->addWidget(m_reasonLabel);

    // Preview expansion toggle sits immediately above the preview.
    auto *previewToggleRow = new QHBoxLayout;
    previewToggleRow->setContentsMargins(0, 0, 0, 0);
    previewToggleRow->setSpacing(4);

    m_previewToggle = new QToolButton(this);
    m_previewToggle->setObjectName(QStringLiteral("previewToggle"));
    m_previewToggle->setText(tr("Show all"));
    m_previewToggle->setCheckable(true);
    m_previewToggle->setAutoRaise(true);

    previewToggleRow->addStretch(1);
    previewToggleRow->addWidget(m_previewToggle);
    outer->addLayout(previewToggleRow);

    m_preview = new QTextBrowser(this);
    m_preview->setObjectName(QStringLiteral("previewView"));
    m_preview->setReadOnly(true);
    m_preview->setOpenExternalLinks(false);
    m_preview->setFixedHeight(96);
    m_preview->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_preview->setFrameShape(QFrame::StyledPanel);
    outer->addWidget(m_preview);

    m_arguments = new QTextBrowser(this);
    m_arguments->setObjectName(QStringLiteral("argumentsView"));
    m_arguments->setReadOnly(true);
    m_arguments->setFixedHeight(140);
    m_arguments->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_arguments->hide();
    outer->addWidget(m_arguments);

    // Buttons row — right-aligned.
    auto *buttons = new QHBoxLayout;
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(6);
    buttons->addStretch(1);

    m_denyButton = new QPushButton(tr("Deny"), this);
    m_denyButton->setObjectName(QStringLiteral("denyButton"));
    setButtonText(m_denyButton, warning);

    m_onceButton = new QPushButton(tr("Allow once"), this);
    m_onceButton->setObjectName(QStringLiteral("allowOnceButton"));
    m_onceButton->setDefault(true);

    m_turnButton = new QPushButton(tr("Allow this turn"), this);
    m_turnButton->setObjectName(QStringLiteral("allowTurnButton"));

    m_chatButton = new QPushButton(tr("Allow this chat"), this);
    m_chatButton->setObjectName(QStringLiteral("allowChatButton"));

    m_alwaysButton = new QPushButton(tr("Always allow"), this);
    m_alwaysButton->setObjectName(QStringLiteral("alwaysButton"));

    buttons->addWidget(m_denyButton);
    buttons->addWidget(m_onceButton);
    buttons->addWidget(m_turnButton);
    buttons->addWidget(m_chatButton);
    buttons->addWidget(m_alwaysButton);
    outer->addLayout(buttons);

    connect(m_denyButton, &QPushButton::clicked, this,
            [this] { emitDecision(ApprovalKind::Deny); });
    connect(m_onceButton, &QPushButton::clicked, this,
            [this] { emitDecision(ApprovalKind::AllowOnce); });
    connect(m_turnButton, &QPushButton::clicked, this,
            [this] { emitDecision(ApprovalKind::AllowTurn); });
    connect(m_chatButton, &QPushButton::clicked, this,
            [this] { emitDecision(ApprovalKind::AllowChat); });
    connect(m_alwaysButton, &QPushButton::clicked, this,
            [this] { emitDecision(ApprovalKind::AlwaysAllow); });
    connect(m_argumentsToggle, &QToolButton::toggled, this, [this](bool on) {
        m_argumentsToggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
        m_arguments->setVisible(on);
    });
    connect(m_previewToggle, &QToolButton::clicked, this, &ApprovalBar::applyPreviewExpansion);
}

void ApprovalBar::showRequest(const ApprovalRequest &request, int index, int total)
{
    m_request = request;
    m_showing = true;

    m_toolLabel->setText(request.toolName);
    m_counterLabel->setText(total > 1 ? tr("· %1 of %2").arg(index).arg(total) : QString());
    m_counterLabel->setVisible(total > 1);
    m_intentLabel->setText(request.intent);
    m_targetLabel->setToolTip(request.target);
    updateTargetLabel();
    m_targetLabel->setVisible(!request.target.isEmpty());
    m_reasonLabel->setText(request.reason);

    m_preview->setPlainText(request.preview.text);
    m_preview->setVisible(!request.preview.text.isEmpty());
    m_previewToggle->setVisible(request.preview.truncated);
    m_previewToggle->setChecked(false);
    applyPreviewExpansion();

    m_arguments->setPlainText(
        QString::fromUtf8(QJsonDocument(request.arguments).toJson(QJsonDocument::Indented)));
    m_arguments->setVisible(false);
    m_argumentsToggle->setChecked(false);

    m_alwaysButton->setVisible(request.persistentAllowed);

    show();
    m_onceButton->setFocus(Qt::OtherFocusReason);
}

void ApprovalBar::clear()
{
    m_showing = false;
    hide();
}

bool ApprovalBar::isShowing() const
{
    return m_showing;
}

void ApprovalBar::emitDecision(ApprovalKind kind)
{
    if (!m_showing)
        return;
    m_showing = false;
    emit decided(kind);
}

void ApprovalBar::updateTargetLabel()
{
    const QFontMetrics fm(m_targetLabel->font());
    m_targetLabel->setText(fm.elidedText(m_request.target, Qt::ElideMiddle, 900));
}

void ApprovalBar::applyPreviewExpansion()
{
    if (m_previewToggle->isChecked()) {
        m_preview->setFixedHeight(320);
        m_previewToggle->setText(tr("Show less"));
    } else {
        m_preview->setFixedHeight(96);
        m_previewToggle->setText(tr("Show all"));
    }
}

void ApprovalBar::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (m_showing) {
            m_showing = false;
            emit dismissed();
        }
        event->accept();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        emitDecision(ApprovalKind::AllowOnce);
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}
