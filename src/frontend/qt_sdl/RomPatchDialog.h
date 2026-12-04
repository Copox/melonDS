/*
    Copyright 2016-2026 melonDS team

    This file is part of melonDS.

    melonDS is free software: you can redistribute it and/or modify it under
    the terms of the GNU General Public License as published by the Free
    Software Foundation, either version 3 of the License, or (at your option)
    any later version.

    melonDS is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
    FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with melonDS. If not, see http://www.gnu.org/licenses/.
*/

#ifndef ROMPATCHDIALOG_H
#define ROMPATCHDIALOG_H

#include <QDialog>
#include <QString>
#include <QTableWidget>

#include <string>

class QLabel;
class QCheckBox;
class QPushButton;
class QDialogButtonBox;
class QDropEvent;

class EmuInstance;

namespace melonDS
{
class RomPatchList;
}

/// Table view that reports when the user finished moving rows around.
class PatchTableWidget : public QTableWidget
{
    Q_OBJECT

public:
    explicit PatchTableWidget(QWidget* parent) : QTableWidget(parent) {}

signals:
    void rowsDropped();

protected:
    void dropEvent(QDropEvent* event) override;
};

class RomPatchDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RomPatchDialog(QWidget* parent);
    ~RomPatchDialog() override;

    static RomPatchDialog* currentDlg;

    /// Set when the user asked for the ROM to be reloaded after saving.
    static bool needsReload;

    static RomPatchDialog* openDlg(QWidget* parent);
    static void closeDlg();

protected:
    void done(int r) override;

private slots:
    void onTableItemChanged(QTableWidgetItem* item);
    void onSelectionChanged();
    void onRowsDropped();
    void onAddClicked();
    void onRemoveClicked();
    void onEnableAllClicked();
    void onDisableAllClicked();
    void onValidateClicked();
    void onScanClicked();
    void onShowInFileManager();
    void onEditPath();
    void onContextMenu(const QPoint& pos);
    void onLogToggled(bool checked);

private:
    void buildUi();
    void rebuildTable(int selectRow = -1);
    void updateDetails();
    void updateButtons();
    void refreshStatusColumn();
    int rowId(int row) const;
    int selectedRow() const;
    bool saveList();
    std::string entryStoredPath(const QString& absolutePath) const;
    void appendEntry(const QString& absolutePath);
    bool validateChain(QString& report);
    bool patchFileInfo(const std::string& path, melonDS::u32& size, melonDS::u32& crc) const;
    QString entryFolder(const std::string& path) const;

    EmuInstance* emuInstance;
    melonDS::RomPatchList* patchList;

    PatchTableWidget* table;
    QLabel* labelRom;
    QLabel* labelHint;
    QLabel* labelFile;
    QLabel* labelFormat;
    QLabel* labelCrcs;
    QCheckBox* chkStrict;
    QCheckBox* chkLogToFile;
    QPushButton* btnAdd;
    QPushButton* btnRemove;
    QPushButton* btnEnableAll;
    QPushButton* btnDisableAll;
    QPushButton* btnValidate;
    QPushButton* btnScan;
    QDialogButtonBox* buttonBox;
    QPushButton* btnReload;

    /// Set when the list was reloaded from disk because it changed underneath us.
    bool reloadedFromDisk;

    bool updating;
};

#endif // ROMPATCHDIALOG_H
