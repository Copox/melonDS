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

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include <QAbstractItemView>
#include <QAction>
#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPoint>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QUrl>
#include <QVBoxLayout>

#include "main.h"
#include "Config.h"
#include "EmuInstance.h"
#include "RomPatchDialog.h"

#include "RomPatchList.h"
#include "CRC32.h"
#include "Patch/PatchEngine.h"

using namespace melonDS;

RomPatchDialog* RomPatchDialog::currentDlg = nullptr;
bool RomPatchDialog::needsReload = false;

namespace
{

constexpr int kColumnEnabled = 0;
constexpr int kColumnIndex = 1;
constexpr int kColumnFile = 2;
constexpr int kColumnNote = 3;
constexpr int kColumnStatus = 4;

const QColor kColorError(0xFF, 0xA0, 0xA0);
const QColor kColorWarning(0xFF, 0xC0, 0x40);

}

void PatchTableWidget::dropEvent(QDropEvent* event)
{
    // Qt moves the row itself; the dialog then re-reads the row order.
    QTableWidget::dropEvent(event);
    emit rowsDropped();
}

RomPatchDialog::RomPatchDialog(QWidget* parent) : QDialog(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle("ROM patches - melonDS");

    // Modal: the patch list object is replaced whenever a ROM is loaded, and
    // this dialog keeps a pointer to it.
    setWindowModality(Qt::ApplicationModal);

    updating = false;
    reloadedFromDisk = false;

    emuInstance = ((MainWindow*)parent)->getEmuInstance();
    patchList = emuInstance->getPatchList();

    // If the .mpl file was edited outside melonDS since it was loaded, offer to
    // pick up the new contents instead of silently overwriting them on OK.
    if (patchList && patchList->Exists)
    {
        const QDateTime onDisk = QFileInfo(QString::fromStdString(patchList->Filename())).lastModified();
        const QDateTime known = emuInstance->getPatchListTimestamp();

        if (known.isValid() && onDisk.isValid() && onDisk != known)
        {
            if (QMessageBox::question(this, "ROM patches",
                                      "The patch list file was modified outside of melonDS.\n\n"
                                      "Reload it from disk? Answering No keeps the version currently "
                                      "in memory and overwrites the file when you press OK.",
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) == QMessageBox::Yes)
            {
                patchList = nullptr;
                patchList = emuInstance->getPatchList();
                reloadedFromDisk = true;
            }
        }
    }

    buildUi();
    rebuildTable();
    updateDetails();
}

RomPatchDialog::~RomPatchDialog() = default;

RomPatchDialog* RomPatchDialog::openDlg(QWidget* parent)
{
    if (currentDlg)
    {
        currentDlg->activateWindow();
        return currentDlg;
    }

    currentDlg = new RomPatchDialog(parent);
    currentDlg->open();
    return currentDlg;
}

void RomPatchDialog::closeDlg()
{
    currentDlg = nullptr;
}

void RomPatchDialog::buildUi()
{
    auto* mainLayout = new QVBoxLayout(this);

    // Target ROM identity
    QString title;
    QString code;

    if (emuInstance->getNDS())
    {
        if (auto cart = emuInstance->getNDS()->NDSCartSlot.GetCart())
        {
            const auto& header = cart->GetHeader();
            title = QString::fromLatin1(header.GameTitle, 12).trimmed();
            code = QString::fromLatin1(header.GameCode, 4);
        }
    }

    QString crctext = "unknown";
    if (emuInstance->hasOriginalHeaderCrc32())
        crctext = QString::asprintf("0x%08X", emuInstance->getOriginalHeaderCrc32());

    labelRom = new QLabel(this);
    labelRom->setTextInteractionFlags(Qt::TextSelectableByMouse);
    labelRom->setText(QString("Target ROM: %1 (%2)  |  size %3 bytes  |  header CRC32 %4")
                      .arg(title, code)
                      .arg(emuInstance->getOriginalROMLength())
                      .arg(crctext));
    mainLayout->addWidget(labelRom);

    labelHint = new QLabel(this);
    labelHint->setWordWrap(true);
    mainLayout->addWidget(labelHint);

    table = new PatchTableWidget(this);
    table->setColumnCount(5);
    table->setRowCount(0);
    table->setHorizontalHeaderLabels({ "On", "#", "Patch file", "Note", "Status" });
    table->verticalHeader()->setVisible(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked |
                           QAbstractItemView::EditKeyPressed);
    table->setDragDropMode(QAbstractItemView::InternalMove);
    table->setDefaultDropAction(Qt::MoveAction);
    table->setDragDropOverwriteMode(false);
    table->setDropIndicatorShown(true);
    table->setContextMenuPolicy(Qt::CustomContextMenu);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(kColumnEnabled, 36);
    table->setColumnWidth(kColumnIndex, 36);
    table->setColumnWidth(kColumnFile, 320);
    table->setColumnWidth(kColumnStatus, 90);
    mainLayout->addWidget(table, 1);

    connect(table, &QTableWidget::itemChanged, this, &RomPatchDialog::onTableItemChanged);
    connect(table, &QTableWidget::itemSelectionChanged, this, &RomPatchDialog::onSelectionChanged);
    connect(table, &QTableWidget::customContextMenuRequested, this, &RomPatchDialog::onContextMenu);
    connect(table, &PatchTableWidget::rowsDropped, this, &RomPatchDialog::onRowsDropped);

    auto* buttonRow = new QHBoxLayout();
    btnAdd = new QPushButton("Add...", this);
    btnRemove = new QPushButton("Remove", this);
    btnEnableAll = new QPushButton("Enable all", this);
    btnDisableAll = new QPushButton("Disable all", this);
    btnValidate = new QPushButton("Validate", this);
    btnScan = new QPushButton("Scan same-name patches...", this);

    buttonRow->addWidget(btnAdd);
    buttonRow->addWidget(btnRemove);
    buttonRow->addSpacing(16);
    buttonRow->addWidget(btnEnableAll);
    buttonRow->addWidget(btnDisableAll);
    buttonRow->addSpacing(16);
    buttonRow->addWidget(btnValidate);
    buttonRow->addWidget(btnScan);
    buttonRow->addStretch(1);
    mainLayout->addLayout(buttonRow);

    connect(btnAdd, &QPushButton::clicked, this, &RomPatchDialog::onAddClicked);
    connect(btnRemove, &QPushButton::clicked, this, &RomPatchDialog::onRemoveClicked);
    connect(btnEnableAll, &QPushButton::clicked, this, &RomPatchDialog::onEnableAllClicked);
    connect(btnDisableAll, &QPushButton::clicked, this, &RomPatchDialog::onDisableAllClicked);
    connect(btnValidate, &QPushButton::clicked, this, &RomPatchDialog::onValidateClicked);
    connect(btnScan, &QPushButton::clicked, this, &RomPatchDialog::onScanClicked);

    auto* details = new QGridLayout();

    labelFile = new QLabel(this);
    labelFile->setTextInteractionFlags(Qt::TextSelectableByMouse);
    labelFormat = new QLabel(this);
    labelCrcs = new QLabel(this);
    labelCrcs->setTextInteractionFlags(Qt::TextSelectableByMouse);

    details->addWidget(new QLabel("File:", this), 0, 0);
    details->addWidget(labelFile, 0, 1);
    details->addWidget(new QLabel("Format:", this), 1, 0);
    details->addWidget(labelFormat, 1, 1);
    details->addWidget(new QLabel("Checksums:", this), 2, 0);
    details->addWidget(labelCrcs, 2, 1);
    details->setColumnStretch(1, 1);

    mainLayout->addLayout(details);

    chkStrict = new QCheckBox("Refuse to load the ROM when a patch fails (strict)", this);
    chkStrict->setChecked(emuInstance->getLocalConfig().GetBool("RomPatch.Strict"));
    mainLayout->addWidget(chkStrict);

    connect(chkStrict, &QCheckBox::toggled, this, [this](bool checked)
    {
        emuInstance->getLocalConfig().SetBool("RomPatch.Strict", checked);
    });

    chkLogToFile = new QCheckBox("Write debug log to logs/melonds.log", this);
    chkLogToFile->setChecked(emuInstance->getLocalConfig().GetBool("Emu.LogToFile"));
    mainLayout->addWidget(chkLogToFile);

    connect(chkLogToFile, &QCheckBox::toggled, this, &RomPatchDialog::onLogToggled);

    buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    btnReload = buttonBox->addButton("Save and Reload", QDialogButtonBox::ActionRole);
    btnReload->setToolTip("Save the list, then read the ROM again so the patches take effect.");
    mainLayout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(btnReload, &QPushButton::clicked, this, [this]()
    {
        needsReload = true;
        accept();
    });

    resize(820, 520);
}

void RomPatchDialog::done(int r)
{
    if (r == QDialog::Accepted)
    {
        if (!saveList())
        {
            needsReload = false;
            QMessageBox::critical(this, "ROM patches", "Failed to write the patch list file.");
            return;
        }

        Config::Save();

        if (!needsReload)
            emuInstance->osdAddMessage(0, "Patch list saved");
    }
    else
    {
        needsReload = false;
    }

    QDialog::done(r);
    closeDlg();
}

void RomPatchDialog::rebuildTable(int selectRow)
{
    updating = true;

    const int keepRow = (selectRow >= 0) ? selectRow : selectedRow();

    table->setRowCount(0);

    if (patchList)
    {
        int row = 0;

        for (auto& entry : patchList->Entries())
        {
            table->insertRow(row);

            auto* onItem = new QTableWidgetItem();
            onItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            onItem->setCheckState(entry.Enabled ? Qt::Checked : Qt::Unchecked);
            onItem->setData(Qt::UserRole, row);
            table->setItem(row, kColumnEnabled, onItem);

            auto* numItem = new QTableWidgetItem(QString::number(row + 1));
            numItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
            table->setItem(row, kColumnIndex, numItem);

            auto* fileItem = new QTableWidgetItem(QString::fromStdString(entry.Path));
            fileItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
            fileItem->setToolTip(QString::fromStdString(emuInstance->resolvePatchPath(entry)));
            table->setItem(row, kColumnFile, fileItem);

            auto* noteItem = new QTableWidgetItem(QString::fromStdString(entry.Description));
            noteItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable |
                               Qt::ItemIsDragEnabled);
            table->setItem(row, kColumnNote, noteItem);

            auto* statusItem = new QTableWidgetItem();
            statusItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
            table->setItem(row, kColumnStatus, statusItem);

            row++;
        }
    }

    updating = false;

    refreshStatusColumn();

    if (!patchList)
        labelHint->setText("No ROM is loaded.");
    else
        labelHint->setText(QString("List file: %1\n"
                                   "Drag rows to set the order they are applied in. "
                                   "Changes take effect with \"Save and Reload\", or when the ROM is loaded again.")
                           .arg(QString::fromStdString(patchList->Filename())));

    if (table->rowCount() > 0)
    {
        const int row = (keepRow >= 0 && keepRow < table->rowCount()) ? keepRow : 0;
        table->selectRow(row);
    }

    updateButtons();
}

// Re-reads the row order after a drag & drop move and applies it to the entries.
void RomPatchDialog::onRowsDropped()
{
    if (updating || !patchList)
        return;

    auto& entries = patchList->Entries();
    const int count = (int)entries.size();
    if (count <= 0)
        return;

    std::vector<int> order;
    order.reserve(count);

    for (int row = 0; row < table->rowCount(); row++)
        order.push_back(rowId(row));

    std::vector<char> seen(count, 0);
    bool valid = ((int)order.size() == count);

    for (int id : order)
    {
        if (id < 0 || id >= count || seen[id])
        {
            valid = false;
            break;
        }

        seen[id] = 1;
    }

    if (!valid)
    {
        // Something unexpected happened; fall back to the stored order.
        rebuildTable();
        return;
    }

    const int movedId = rowId(selectedRow());

    std::vector<RomPatchEntry> reordered;
    reordered.reserve(count);

    std::vector<int> newRowOfId(count, -1);

    for (int newRow = 0; newRow < count; newRow++)
    {
        reordered.push_back(entries[order[newRow]]);
        newRowOfId[order[newRow]] = newRow;
    }

    entries = std::move(reordered);

    rebuildTable((movedId >= 0 && movedId < count) ? newRowOfId[movedId] : -1);
}

void RomPatchDialog::onTableItemChanged(QTableWidgetItem* item)
{
    if (updating || !patchList || !item)
        return;

    const int row = item->row();
    if (row < 0 || (size_t)row >= patchList->Entries().size())
        return;

    auto& entry = patchList->Entries()[row];

    if (item->column() == kColumnEnabled)
        entry.Enabled = (item->checkState() == Qt::Checked);
    else if (item->column() == kColumnNote)
        entry.Description = item->text().toStdString();
}

void RomPatchDialog::onSelectionChanged()
{
    updateDetails();
    updateButtons();
}

int RomPatchDialog::selectedRow() const
{
    return table->currentRow();
}

int RomPatchDialog::rowId(int row) const
{
    if (row < 0)
        return -1;

    QTableWidgetItem* item = table->item(row, kColumnEnabled);
    return item ? item->data(Qt::UserRole).toInt() : -1;
}

void RomPatchDialog::updateDetails()
{
    const int row = selectedRow();

    if (!patchList || row < 0 || (size_t)row >= patchList->Entries().size())
    {
        labelFile->setText("-");
        labelFormat->setText("-");
        labelCrcs->setText("-");
        return;
    }

    auto& entry = patchList->Entries()[row];
    const std::string path = emuInstance->resolvePatchPath(entry);

    labelFile->setText(QString::fromStdString(path));

    QString format = "missing";
    QFile file(QString::fromStdString(path));
    if (file.open(QIODevice::ReadOnly))
    {
        const QByteArray head = file.read(8);
        file.close();

        Patch::Format fmt = Patch::Detect((const u8*)head.constData(), (u32)head.size());
        if (fmt == Patch::Format::None)
            format = "unsupported";
        else
            format = QString::fromLatin1(Patch::FormatName(fmt));
    }

    labelFormat->setText(format);

    QString crcs;
    if (entry.HasInCrc)
        crcs += QString::asprintf("in 0x%08X   ", entry.InCrc);
    if (entry.HasOutCrc)
        crcs += QString::asprintf("out 0x%08X", entry.OutCrc);
    if (crcs.isEmpty())
        crcs = "not recorded yet (use Validate)";

    labelCrcs->setText(crcs);
}

void RomPatchDialog::refreshStatusColumn()
{
    if (!patchList || updating)
        return;

    updating = true;

    for (int row = 0; row < table->rowCount(); row++)
    {
        if ((size_t)row >= patchList->Entries().size())
            break;

        auto& entry = patchList->Entries()[row];
        const std::string path = emuInstance->resolvePatchPath(entry);

        QString status;
        QBrush brush; // NoBrush: keep the default text colour

        if (!QFile::exists(QString::fromStdString(path)))
        {
            status = "missing";
            brush = QBrush(kColorError);
        }
        else
        {
            QFile file(QString::fromStdString(path));
            if (!file.open(QIODevice::ReadOnly))
            {
                status = "unreadable";
                brush = QBrush(kColorError);
            }
            else
            {
                const QByteArray head = file.read(8);
                file.close();

                const Patch::Format fmt = Patch::Detect((const u8*)head.constData(), (u32)head.size());
                if (fmt == Patch::Format::None)
                {
                    status = "unsupported";
                    brush = QBrush(kColorError);
                }
                else if (entry.HasFileInfo)
                {
                    u32 size = 0;
                    u32 crc = 0;

                    if (patchFileInfo(path, size, crc) && (size != entry.PatchSize || crc != entry.PatchCrc32))
                    {
                        status = "crc?";
                        brush = QBrush(kColorWarning);
                    }
                    else
                    {
                        status = "OK";
                    }
                }
                else
                {
                    status = "OK";
                }
            }
        }

        QTableWidgetItem* item = table->item(row, kColumnStatus);
        if (item)
        {
            item->setText(status);
            item->setForeground(brush);
        }
    }

    updating = false;
}

void RomPatchDialog::updateButtons()
{
    const bool hasSelection = (selectedRow() >= 0);
    const int rows = table->rowCount();

    btnRemove->setEnabled(hasSelection);
    btnEnableAll->setEnabled(rows > 0);
    btnDisableAll->setEnabled(rows > 0);
    btnValidate->setEnabled(rows > 0);
    btnAdd->setEnabled(patchList != nullptr);
    btnScan->setEnabled(!emuInstance->getLastROMFile().isEmpty());
}

std::string RomPatchDialog::entryStoredPath(const QString& absolutePath) const
{
    if (patchList)
    {
        const QString listPath = QString::fromStdString(patchList->Filename());
        const int sep = listPath.lastIndexOf('/');
        const QString listDir = (sep != -1) ? listPath.left(sep) : QString();

        if (!listDir.isEmpty() && absolutePath.startsWith(listDir + '/'))
            return absolutePath.mid(listDir.size() + 1).toStdString();
    }

    return absolutePath.toStdString();
}

QString RomPatchDialog::entryFolder(const std::string& path) const
{
    const QString full = QString::fromStdString(path);
    const int sep = full.lastIndexOf('/');
    return (sep != -1) ? full.left(sep) : QString();
}

void RomPatchDialog::appendEntry(const QString& absolutePath)
{
    if (!patchList)
        return;

    const std::string stored = entryStoredPath(absolutePath);

    for (auto& entry : patchList->Entries())
    {
        if (entry.Path == stored)
            return;
    }

    RomPatchEntry entry;
    entry.Enabled = true;
    entry.Path = stored;

    patchList->Entries().push_back(entry);
}

void RomPatchDialog::onAddClicked()
{
    if (!patchList)
        return;

    QString startdir = emuInstance->getLocalConfig().GetQString("Patch.LastDirectory");

    if (startdir.isEmpty() || !QFileInfo(startdir).isDir())
    {
        const QString listPath = QString::fromStdString(patchList->Filename());
        const int sep = listPath.lastIndexOf('/');
        startdir = (sep != -1) ? listPath.left(sep) : QString();
    }

    const QStringList files = QFileDialog::getOpenFileNames(this, "Add patch files", startdir,
        "Patch files (*.bps *.ups *.ips *.ips32);;All files (*)");

    if (files.isEmpty())
        return;

    for (const auto& file : files)
        appendEntry(file);

    emuInstance->getLocalConfig().SetQString("Patch.LastDirectory", entryFolder(files.first().toStdString()));

    rebuildTable();

    const int last = table->rowCount() - 1;
    if (last >= 0)
    {
        table->selectRow(last);
        table->scrollToItem(table->item(last, kColumnFile));
    }
}

void RomPatchDialog::onRemoveClicked()
{
    if (!patchList)
        return;

    QList<int> rows;
    for (const QModelIndex& index : table->selectionModel()->selectedRows())
        rows.append(index.row());

    if (rows.isEmpty())
        return;

    std::sort(rows.begin(), rows.end(), std::greater<int>());

    for (int row : rows)
    {
        if (row >= 0 && (size_t)row < patchList->Entries().size())
            patchList->Entries().erase(patchList->Entries().begin() + row);
    }

    rebuildTable();

    if (table->rowCount() > 0 && selectedRow() < 0)
        table->selectRow(0);

    updateDetails();
}

void RomPatchDialog::onEnableAllClicked()
{
    if (!patchList)
        return;

    for (auto& entry : patchList->Entries())
        entry.Enabled = true;

    rebuildTable();
}

void RomPatchDialog::onDisableAllClicked()
{
    if (!patchList)
        return;

    for (auto& entry : patchList->Entries())
        entry.Enabled = false;

    rebuildTable();
}

void RomPatchDialog::onContextMenu(const QPoint& pos)
{
    if (!patchList)
        return;

    const QModelIndex index = table->indexAt(pos);
    if (!index.isValid())
        return;

    table->selectRow(index.row());

    QMenu menu(this);
    QAction* showAction = menu.addAction("Show in file manager");
    QAction* editAction = menu.addAction("Edit path...");
    menu.addSeparator();
    QAction* removeAction = menu.addAction("Remove");

    QAction* chosen = menu.exec(table->viewport()->mapToGlobal(pos));

    if (chosen == showAction)
        onShowInFileManager();
    else if (chosen == editAction)
        onEditPath();
    else if (chosen == removeAction)
        onRemoveClicked();
}

void RomPatchDialog::onShowInFileManager()
{
    if (!patchList)
        return;

    const int row = selectedRow();
    if (row < 0 || (size_t)row >= patchList->Entries().size())
        return;

    const std::string path = emuInstance->resolvePatchPath(patchList->Entries()[row]);
    const QString folder = entryFolder(path);

    if (folder.isEmpty())
        return;

    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void RomPatchDialog::onEditPath()
{
    if (!patchList)
        return;

    const int row = selectedRow();
    if (row < 0 || (size_t)row >= patchList->Entries().size())
        return;

    auto& entry = patchList->Entries()[row];
    const QString current = QString::fromStdString(emuInstance->resolvePatchPath(entry));

    bool ok = false;
    const QString path = QInputDialog::getText(this, "ROM patches", "Patch file path:",
                                               QLineEdit::Normal, current, &ok);

    if (!ok || path.isEmpty())
        return;

    entry.Path = entryStoredPath(path);

    rebuildTable(row);
    updateDetails();
}

void RomPatchDialog::onLogToggled(bool checked)
{
    emuInstance->setLogToFileEnabled(checked);
    Config::Save();

    if (checked)
    {
        emuInstance->osdAddMessage(0, "Log file enabled");
    }
}

bool RomPatchDialog::patchFileInfo(const std::string& path, u32& size, u32& crc) const
{
    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::ReadOnly))
        return false;

    size = (u32)file.size();
    crc = 0;

    // Streamed: a whole-ROM patch can be tens of megabytes and must not be
    // loaded in one piece just to display its status.
    while (true)
    {
        const QByteArray block = file.read(1024 * 1024);
        if (block.isEmpty())
            break;

        crc = CRC32((const u8*)block.constData(), (int)block.size(), crc);
    }

    file.close();

    return true;
}

void RomPatchDialog::onScanClicked()
{
    if (!patchList)
        return;

    const QStringList romfiles = emuInstance->getLastROMFile();
    if (romfiles.isEmpty())
        return;

    const QString romfile = romfiles.last();
    QString dir;
    QString name = romfile;

    const int sep = romfile.lastIndexOf('/');
    if (sep != -1)
    {
        dir = romfile.left(sep);
        name = romfile.mid(sep + 1);
    }

    QStringList names;
    names << name;

    const int dot = name.lastIndexOf('.');
    if (dot > 0)
        names << name.left(dot);

    static const char* const suffixes[] = { ".bps", ".ups", ".ips", ".ips32" };

    int found = 0;

    // Same order as the automatic loader: format first, then name variant.
    for (const char* suffix : suffixes)
    {
        for (const auto& variant : names)
        {
            QString path = dir;
            if (!path.isEmpty())
                path += '/';
            path += variant;
            path += suffix;

            if (!QFile::exists(path))
                continue;

            appendEntry(path);
            found++;
        }
    }

    rebuildTable();

    if (found == 0)
        QMessageBox::information(this, "ROM patches", "No same-named patch files were found next to the ROM.");
    else
        QMessageBox::information(this, "ROM patches", QString("Added %1 patch file(s) to the list.").arg(found));
}

bool RomPatchDialog::validateChain(QString& report)
{
    report.clear();

    if (!patchList || patchList->Empty())
    {
        report = "The patch list is empty.";
        return false;
    }

    std::unique_ptr<u8[]> data;
    u32 len = 0;

    if (!emuInstance->loadUnpatchedROMData(data, len) || !data)
    {
        report = "Cannot read the ROM file.";
        return false;
    }

    QStringList lines;
    lines << QString::asprintf("Input: %u bytes, crc32 0x%08X", len, CRC32(data.get(), (int)len, 0));

    bool ok = true;
    int index = 0;

    for (auto& entry : patchList->Entries())
    {
        index++;

        if (!entry.Enabled)
            continue;

        const std::string path = emuInstance->resolvePatchPath(entry);

        QFile file(QString::fromStdString(path));
        if (!file.open(QIODevice::ReadOnly))
        {
            lines << QString::asprintf("#%d: cannot open %s", index, path.c_str());
            ok = false;
            break;
        }

        const QByteArray blob = file.readAll();
        file.close();

        Patch::Format fmt = Patch::Detect((const u8*)blob.constData(), (u32)blob.size());
        if (fmt == Patch::Format::None)
        {
            lines << QString::asprintf("#%d: unsupported patch file, %s", index, path.c_str());
            ok = false;
            break;
        }

        Patch::Result res = Patch::Apply(fmt, data.get(), len, (const u8*)blob.constData(), (u32)blob.size());
        if (!res.IsOk())
        {
            lines << QString::asprintf("#%d: %s failed: %s", index, path.c_str(), res.Error.c_str());
            ok = false;
            break;
        }

        lines << QString::asprintf("#%d: %s (%s) %u -> %u bytes, crc32 0x%08X",
                                   index, path.c_str(), Patch::FormatName(fmt),
                                   len, res.Length, CRC32(res.Data.get(), (int)res.Length, 0));

        entry.InCrc = CRC32(data.get(), (int)len, 0);
        entry.HasInCrc = true;
        entry.OutCrc = CRC32(res.Data.get(), (int)res.Length, 0);
        entry.HasOutCrc = true;

        entry.PatchSize = (u32)blob.size();
        entry.PatchCrc32 = CRC32((const u8*)blob.constData(), (int)blob.size(), 0);
        entry.HasFileInfo = true;

        data = std::move(res.Data);
        len = res.Length;
    }

    if (ok)
        lines << "The chain is valid.";
    else
        lines << "The chain is NOT valid.";

    report = lines.join('\n');

    refreshStatusColumn();
    updateDetails();

    return ok;
}

void RomPatchDialog::onValidateClicked()
{
    QString report;

    if (validateChain(report))
        QMessageBox::information(this, "ROM patches", report);
    else
        QMessageBox::warning(this, "ROM patches", report);
}

bool RomPatchDialog::saveList()
{
    if (!patchList)
        return false;

    patchList->HasRomInfo = true;
    patchList->RomSize = emuInstance->getOriginalROMLength();
    patchList->RomCrc32 = emuInstance->getOriginalHeaderCrc32();

    if (emuInstance->getNDS())
    {
        if (auto cart = emuInstance->getNDS()->NDSCartSlot.GetCart())
            patchList->RomGameCode = cart->GetHeader().GameCodeAsU32();
    }

    if (!patchList->Save())
        return false;

    emuInstance->setPatchListTimestamp(QFileInfo(QString::fromStdString(patchList->Filename())).lastModified());

    return true;
}
