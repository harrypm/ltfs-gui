#pragma once

#include "app/Widgets.h"

#include <QWidget>

class QCheckBox;
class QLineEdit;
class QRadioButton;

class SettingsTab : public QWidget {
    Q_OBJECT
public:
    explicit SettingsTab(QWidget *parent = nullptr);

signals:
    void toolsDirChanged();
    void pollingChanged(bool enabled);

private:
    void showDetected();

    QRadioButton *m_system = nullptr;
    QRadioButton *m_light = nullptr;
    QRadioButton *m_dark = nullptr;
    QLineEdit *m_toolsDir = nullptr;
    QLabel *m_detected = nullptr;
    QCheckBox *m_polling = nullptr;
};
