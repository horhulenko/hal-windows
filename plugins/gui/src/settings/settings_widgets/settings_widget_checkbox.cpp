#include "gui/settings/settings_widgets/settings_widget_checkbox.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPair>

#include <QCheckBox>
#include <QStringList>

#include "gui/gui_globals.h"
#include "gui/settings/settings_items/settings_item_checkbox.h"

namespace hal
{
    SettingsWidgetCheckbox::SettingsWidgetCheckbox(SettingsItemCheckbox *item, QWidget *parent)
        : SettingsWidget(item, parent)
    {
        // the switch sits on the right of the title, so a row with a yes/no setting stays as slim as its text
        m_check_box = new QCheckBox(this);
        m_check_box->setToolTip(item->label());
        m_check_box->setCursor(Qt::PointingHandCursor);
        connect(m_check_box, &QCheckBox::clicked, this, &SettingsWidgetCheckbox::on_state_changed);
        m_top_bar->addSpacing(8);
        m_top_bar->addWidget(m_check_box);
        mContainer->setContentsMargins(0, 0, 0, 0);

        /*
        QLabel* label = new QLabel(item->description(),this);
        layout->addWidget(label);
        */
        load(item->value());

        //connect(this, &SettingsWidgetCheckbox::valueChanged, item, SettingsItemCheckbox::
    }

    void SettingsWidgetCheckbox::load(const QVariant& value)
    {
        m_check_box->setChecked(value.toBool());
    }

    QVariant SettingsWidgetCheckbox::value()
    {
        return QVariant(m_check_box->isChecked());
    }

    void SettingsWidgetCheckbox::on_state_changed(bool checked)
    {
        Q_UNUSED(checked);
        
        trigger_setting_updated();
    }
}
