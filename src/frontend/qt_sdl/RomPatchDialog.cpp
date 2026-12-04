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

#include <memory>
#include <utility>

#include <QAbstractItemView>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include "main.h"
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

}

RomPatchDialog::RomPatchDialog(QWidget* parent) : QDialog(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle("ROM patches - melonDS");

    // Modal: the patch list object is replaced whenever a ROM is loaded, and
    // this dialog keeps a pointer to it.
    setWindowModality(Qt::ApplicationModal);

    updating = false;

    emuInstance = ((MainWindow*)parent)->getEmuInstance();
    patchList = emuInstance->getPatchList();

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
    QString title = "";
    QString code = "";

    if (auto cart = emuInstance->getNDS()->NDSCartSlot.GetCart())
    {
        const auto& header = cart->GetHeader();
        title = QString::fromLatin1(header.GameTitle, 12).trimmed();
        code = QString::fromLatin1(header.GameCode, 4);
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

    table = new QTableWidget(0, 4, this);
    table->setHorizontalHeaderLabels({ "On", "#", "Patch file", "Note" });
    table->verticalHeader()->setVisible(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked |
                           QAbstractItemView::EditKeyPressed);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(kColumnEnabled, 36);
    table->setColumnWidth(kColumnIndex, 36);
    table->setColumnWidth(kColumnFile, 340);
    mainLayout->addWidget(table, 1);

    connect(table, &QTableWidget::itemChanged, this, &RomPatchDialog::onTableItemChanged);
    connect(table, &QTableWidget::itemSelectionChanged, this, &RomPatchDialog::onSelectionChanged);

    auto* buttonRow = new QHBoxLayout();
    btnAdd = new QPushButton("Add...", this);
    btnRemove = new QPushButton("Remove", this);
    btnUp = new QPushButton("Up", this);
    btnDown = new QPushButton("Down", this);
    btnValidate = new QPushButton("Validate", this);
    btnScan = new QPushButton("Scan same-name patches...", this);

    buttonRow->addWidget(btnAdd);
    buttonRow->addWidget(btnRemove);
    buttonRow->addWidget(btnUp);
    buttonRow->addWidget(btnDown);
    buttonRow->addSpacing(16);
    buttonRow->addWidget(btnValidate);
    buttonRow->addWidget(btnScan);
    buttonRow->addStretch(1);
    mainLayout->addLayout(buttonRow);

    connect(btnAdd, &QPushButton::clicked, this, &RomPatchDialog::onAddClicked);
    connect(btnRemove, &QPushButton::clicked, this, &RomPatchDialog::onRemoveClicked);
    connect(btnUp, &QPushButton::clicked, this, &RomPatchDialog::onUpClicked);
    connect(btnDown, &QPushButton::clicked, this, &RomPatchDialog::onDownClicked);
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

    resize(780, 500);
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

void RomPatchDialog::rebuildTable()
{
    updating = true;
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
            table->setItem(row, kColumnEnabled, onItem);

            auto* numItem = new QTableWidgetItem(QString::number(row + 1));
            numItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            table->setItem(row, kColumnIndex, numItem);

            auto* fileItem = new QTableWidgetItem(QString::fromStdString(entry.Path));
            fileItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            table->setItem(row, kColumnFile, fileItem);

            auto* noteItem = new QTableWidgetItem(QString::fromStdString(entry.Description));
            table->setItem(row, kColumnNote, noteItem);

            row++;
        }

        if (row > 0)
            table->selectRow(0);
    }

    updating = false;

    // The hint depends on whether a list file already exists.
    if (!patchList)
    {
        labelHint->setText("No ROM is loaded.");
    }
    else
    {
        labelHint->setText(QString("List file: %1  -  changes take effect with \"Save and Reload\", "
                                   "or when the ROM is loaded again.")
                           .arg(QString::fromStdString(patchList->Filename())));
    }

    updateButtons();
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

int RomPatchDialog::currentRow() const
{
    return table->currentRow();
}

void RomPatchDialog::updateDetails()
{
    const int row = currentRow();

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

void RomPatchDialog::updateButtons()
{
    const bool hasSelection = (currentRow() >= 0);
    const int rows = table->rowCount();

    btnRemove->setEnabled(hasSelection);
    btnUp->setEnabled(hasSelection && currentRow() > 0);
    btnDown->setEnabled(hasSelection && currentRow() < (rows - 1));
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

    QString startdir;
    const QString listPath = QString::fromStdString(patchList->Filename());
    const int sep = listPath.lastIndexOf('/');
    if (sep != -1)
        startdir = listPath.left(sep);

    const QStringList files = QFileDialog::getOpenFileNames(this, "Add patch files", startdir,
        "Patch files (*.bps *.ups *.ips *.ips32);;All files (*)");

    if (files.isEmpty())
        return;

    for (const auto& file : files)
        appendEntry(file);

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

    const int row = currentRow();
    if (row < 0 || (size_t)row >= patchList->Entries().size())
        return;

    patchList->Entries().erase(patchList->Entries().begin() + row);
    rebuildTable();

    if (table->rowCount() > 0)
    {
        const int next = (row < table->rowCount()) ? row : (table->rowCount() - 1);
        table->selectRow(next);
    }

    updateDetails();
}

void RomPatchDialog::onUpClicked()
{
    if (!patchList)
        return;

    const int row = currentRow();
    if (row <= 0 || (size_t)row >= patchList->Entries().size())
        return;

    std::swap(patchList->Entries()[row - 1], patchList->Entries()[row]);
    rebuildTable();
    table->selectRow(row - 1);
    updateDetails();
}

void RomPatchDialog::onDownClicked()
{
    if (!patchList)
        return;

    const int row = currentRow();
    if (row < 0 || (size_t)(row + 1) >= patchList->Entries().size())
        return;

    std::swap(patchList->Entries()[row], patchList->Entries()[row + 1]);
    rebuildTable();
    table->selectRow(row + 1);
    updateDetails();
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

        data = std::move(res.Data);
        len = res.Length;
    }

    if (ok)
        lines << "The chain is valid.";
    else
        lines << "The chain is NOT valid.";

    report = lines.join('\n');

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

    if (auto cart = emuInstance->getNDS()->NDSCartSlot.GetCart())
        patchList->RomGameCode = cart->GetHeader().GameCodeAsU32();

    return patchList->Save();
}
