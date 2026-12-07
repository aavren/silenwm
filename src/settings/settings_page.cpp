#include "silenwm/settings/settings_page.hpp"
#include <QScrollArea>
#include <QVBoxLayout>

namespace silenwm {

void SettingsPage::setup_scroll_area() {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* content = new QWidget();
    content->setLayout(new QVBoxLayout());
    content->layout()->setContentsMargins(24, 24, 24, 24);
    content->layout()->setSpacing(16);

    scroll->setWidget(content);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(scroll);
}

}  // namespace silenwm