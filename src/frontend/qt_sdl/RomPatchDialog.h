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

#include <string>

class QTableWidget;
class QTableWidgetItem;
class QLabel;
class QCheckBox;
class QPushButton;
class QDialogButtonBox;

class EmuInstance;

namespace melonDS
{
class RomPatchList;
}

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
    void onAddClicked();
    void onRemoveClicked();
    void onUpClicked();
    void onDownClicked();
    void onValidateClicked();
    void onScanClicked();

private:
    void buildUi();
    void rebuildTable();
    void updateDetails();
    void updateButtons();
    int currentRow() const;
    bool saveList();
    std::string entryStoredPath(const QString& absolutePath) const;
    void appendEntry(const QString& absolutePath);
    bool validateChain(QString& report);

    EmuInstance* emuInstance;
    melonDS::RomPatchList* patchList;

    QTableWidget* table;
    QLabel* labelRom;
    QLabel* labelHint;
    QLabel* labelFile;
    QLabel* labelFormat;
    QLabel* labelCrcs;
    QCheckBox* chkStrict;
    QPushButton* btnAdd;
    QPushButton* btnRemove;
    QPushButton* btnUp;
    QPushButton* btnDown;
    QPushButton* btnValidate;
    QPushButton* btnScan;
    QDialogButtonBox* buttonBox;
    QPushButton* btnReload;

    bool updating;
};

#endif // ROMPATCHDIALOG_H
