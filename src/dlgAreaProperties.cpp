/***************************************************************************
 *   Copyright (C) 2026 by Jens Wegener - code@jenswegener.net             *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
 ***************************************************************************/

#include "dlgAreaProperties.h"

#include "TArea.h"
#include "TMap.h"
#include "TRoomDB.h"
#include "mudlet.h"
#include "uiDesign.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QHash>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {
// On an entry of the parent area list, the area's TArea::serial() when the list was made
constexpr int scmSerialRole = Qt::UserRole + 1;
} // namespace

dlgAreaProperties::dlgAreaProperties(TMap* pMap, const int areaId, QWidget* parent)
: QDialog(parent)
, mpMap(pMap)
, mAreaId(areaId)
, mMapGeneration(pMap->mpRoomDB->mapGeneration())
{
    setAttribute(Qt::WA_DeleteOnClose);
    setObjectName(qsl("areaPropertiesDialog"));
    //: Title of the dialog editing one area's properties, opened from Configure Areas; %1 is the area's name
    setWindowTitle(tr("Area properties: %1").arg(pMap->mpRoomDB->getAreaNamesMap().value(areaId)));
    const TArea* pArea = pMap->mpRoomDB->getArea(areaId);
    mAreaSerial = pArea ? pArea->serial() : 0;

    auto* pOuter = new QVBoxLayout(this);
    pOuter->setContentsMargins(0, 0, 0, 0);
    // Sheets go on this, not the dialog: a profile's Lua stylesheet replaces the dialog's on every show
    mpShell = new QWidget(this);
    mpShell->setObjectName(qsl("areaPropertiesShell"));
    uiDesign::markAsShellSurface(mpShell);
    pOuter->addWidget(mpShell);
    auto* pLayout = new QVBoxLayout(mpShell);

    auto* pForm = new QWidget(mpShell);
    pForm->setObjectName(qsl("areaPropertiesForm"));
    pLayout->addWidget(pForm);
    auto* pFormLayout = new QFormLayout(pForm);
    pFormLayout->setContentsMargins(0, 0, 0, 0);
    buildParentRow(pFormLayout);
    buildExploration(pLayout);

    auto* pButtons = new QDialogButtonBox(mpShell);
    pButtons->setObjectName(qsl("areaPropertiesButtons"));
    if (mpParentList) {
        pButtons->setStandardButtons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        pButtons->button(QDialogButtonBox::Ok)->setProperty(uiDesign::scmProp_primaryButton, true);
        connect(pButtons, &QDialogButtonBox::accepted, this, &dlgAreaProperties::accept);
    } else {
        pForm->hide();
        pButtons->setStandardButtons(QDialogButtonBox::Close);
    }
    connect(pButtons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    pLayout->addStretch(1);
    pLayout->addWidget(pButtons);

    applyAreaPropertiesStyle();
    uiDesign::restyleOnInputHeightChange({mpShell}, this, [this]() {
        applyAreaPropertiesStyle();
    });
    connect(mudlet::self(), &mudlet::signal_appearanceChanged, this, &dlgAreaProperties::applyAreaPropertiesStyle);
}

// The area it is nested in, or none for the top level: any area but itself, the ones inside it, which would make a loop,
// and the default area, which holds the rooms of no area and nothing else
void dlgAreaProperties::buildParentRow(QFormLayout* pFormLayout)
{
    if (mAreaId < 1) {
        return;
    }
    QWidget* pForm = pFormLayout->parentWidget();
    const QMap<int, QString>& names = mpMap->mpRoomDB->getAreaNamesMap();
    const std::optional<int> currentParent = mpMap->mpRoomDB->getAreaParent(mAreaId);
    const QList<int> inside = mpMap->mpRoomDB->getAreaChildren(mAreaId, true);
    QList<int> candidates;
    QHash<QString, int> nameCounts;
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        ++nameCounts[it.value()];
        // The current parent stays on offer whatever a hand-edited map file made of it, so OK untouched changes nothing
        if (it.key() == currentParent || (it.key() > 0 && it.key() != mAreaId && !inside.contains(it.key()))) {
            candidates << it.key();
        }
    }
    std::sort(candidates.begin(), candidates.end(), [&names](const int a, const int b) {
        return QString::localeAwareCompare(names.value(a), names.value(b)) < 0;
    });

    mpParentList = new QComboBox(pForm);
    mpParentList->setObjectName(qsl("areaPropertiesParent"));
    //: The entry of the parent area list that puts the area at the top level, nested in no other area
    mpParentList->addItem(tr("(none, top level)"));
    for (const int id : std::as_const(candidates)) {
        const QString& name = names.value(id);
        // Two areas can share a name, and only their IDs tell them apart then
        //: An area in the parent area list whose name another area shares too; %1 is the name, %2 the area's ID
        mpParentList->addItem(nameCounts.value(name) > 1 ? tr("%1 (ID %2)").arg(name, QString::number(id)) : name, id);
        // To tell it on OK from another area a script made under its ID meanwhile; 0 for one that only has a name
        const TArea* pCandidate = mpMap->mpRoomDB->getArea(id);
        mpParentList->setItemData(mpParentList->count() - 1, pCandidate ? pCandidate->serial() : 0, scmSerialRole);
    }
    if (currentParent) {
        mpParentList->setCurrentIndex(mpParentList->findData(*currentParent));
    }
    mInitialParentIndex = mpParentList->currentIndex();
    //: Tooltip of the parent area list in the area properties dialog
    mpParentList->setToolTip(tr("<p>The area this one is grouped under, such as the continent a zone is on.</p>"));
    //: Name a screen reader announces for the parent area list in the area properties dialog
    mpParentList->setAccessibleName(tr("Parent area"));
    //: Label of the list choosing the area this one is nested in
    auto* pLabel = new QLabel(tr("Parent area"), pForm);
    pLabel->setBuddy(mpParentList);
    pFormLayout->addRow(pLabel, mpParentList);
}

// What is mapped of the area, as getAreaExploration() and getAreaConnections() count it, when the dialog opened
void dlgAreaProperties::buildExploration(QVBoxLayout* pLayout)
{
    TRoomDB* pRoomDB = mpMap->mpRoomDB.get();
    // An area that so far only has a name has no rooms, and so no neighbours
    const TRoomDB::AreaExploration exploration = pRoomDB->areaExploration(mAreaId).value_or(TRoomDB::AreaExploration{});
    const QMap<int, TRoomDB::AreaNeighbour> connections = pRoomDB->areaConnections(mAreaId).value_or(QMap<int, TRoomDB::AreaNeighbour>{});
    const QMap<int, QString>& names = pRoomDB->getAreaNamesMap();

    auto* pBox = new QWidget(mpShell);
    pBox->setObjectName(qsl("areaPropertiesExploration"));
    auto* pBoxLayout = new QFormLayout(pBox);
    pBoxLayout->setContentsMargins(0, 0, 0, 0);
    //: Heading over what the area properties dialog shows of how much of the area is mapped
    auto* pHeading = new QLabel(tr("Mapped so far"), pBox);
    pHeading->setObjectName(qsl("areaPropertiesExplorationHeading"));
    pBoxLayout->addRow(pHeading);
    const auto addRow = [pBox, pBoxLayout](const QString& label, const QString& value, const QString& objectName) {
        auto* pValue = new QLabel(value, pBox);
        pValue->setObjectName(objectName);
        pValue->setWordWrap(true);
        pValue->setTextFormat(Qt::PlainText);
        pValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto* pLabel = new QLabel(label, pBox);
        pLabel->setBuddy(pValue);
        pBoxLayout->addRow(pLabel, pValue);
    };

    //: Label of the number of rooms mapped in an area, in the area properties dialog
    addRow(tr("Rooms"), QLocale().toString(exploration.rooms), qsl("areaPropertiesRooms"));
    addRow(
            //: Label of the exits in an area known to exist but not mapped yet (exit stubs), in the area properties dialog
            tr("Unexplored exits"),
            exploration.openExits == 0
                    //: There are no unexplored exits in the area
                    ? tr("none", "no unexplored exits")
                    //: Unexplored exits in an area; %1 is how many, %Ln the number of rooms they leave from
                    : tr("%1 in %Ln room(s)", nullptr, exploration.roomsWithOpenExits.size()).arg(QLocale().toString(exploration.openExits)),
            qsl("areaPropertiesUnexplored"));

    QList<int> neighbourIds = connections.keys();
    std::sort(neighbourIds.begin(), neighbourIds.end(), [&names](const int a, const int b) {
        const int byName = QString::localeAwareCompare(names.value(a), names.value(b));
        return byName < 0 || (byName == 0 && a < b);
    });
    QStringList lines;
    for (const int id : std::as_const(neighbourIds)) {
        const TRoomDB::AreaNeighbour& neighbour = connections[id];
        QStringList counts;
        if (!neighbour.exits.isEmpty()) {
            //: How many exits lead from this area into a neighbouring one
            counts << tr("%Ln way(s) out", nullptr, neighbour.exits.size());
        }
        if (!neighbour.entrances.isEmpty()) {
            //: How many exits lead from a neighbouring area into this one
            counts << tr("%Ln way(s) in", nullptr, neighbour.entrances.size());
        }
        const QString& name = names.value(id);
        // Two areas can share a name, and only their IDs tell them apart then
        const bool shared = std::count(names.cbegin(), names.cend(), name) > 1;
        //: A neighbouring area whose name another area shares too; %1 is the name, %2 the area's ID
        const QString shownName = shared ? tr("%1 (ID %2)").arg(name, QString::number(id)) : name;
        //: A neighbouring area in the area properties dialog; %1 is its name, %2 how many ways lead out and in, such as "2 ways out, 1 way in"
        lines << tr("%1 (%2)").arg(shownName, counts.join(tr(", ", "separates the counts of ways out and in")));
    }
    //: Label of the areas the area has exits to or entrances from, in the area properties dialog
    addRow(tr("Neighbouring areas"),
           //: The area has no exits to or entrances from another area
           lines.isEmpty() ? tr("none", "no neighbouring areas") : lines.join(QChar::LineFeed),
           qsl("areaPropertiesNeighbours"));
    pLayout->addWidget(pBox);
}

void dlgAreaProperties::accept()
{
    if (!parentEdited()) {
        QDialog::accept();
        return;
    }
    if (!mpMap || mpMap->mpRoomDB->mapGeneration() != mMapGeneration) {
        //: Shown on OK when a script loaded or deleted the map while the area properties dialog was open
        tellNothingWasKept(tr("The map was replaced while this was open, so nothing was kept."));
        QDialog::reject();
        return;
    }
    // setAreaParent() is refused then too: an export runs events between areas, and could save parents that never were
    // the map's at one time. The choice stays, for OK again once it is over.
    if (mpMap->mapOperationInProgress()) {
        //: Title of the message saying why the area properties could not be kept
        QMessageBox::warning(this, tr("Area properties"),
                             //: Shown on OK in the area properties dialog while the map is being loaded or saved
                             tr("The map is being loaded or saved. Press OK again once that is done."));
        return;
    }
    if (!mpMap->mpRoomDB->getAreaNamesMap().contains(mAreaId)) {
        //: Shown on OK when a script deleted the area while the area properties dialog was open
        tellNothingWasKept(tr("The area was deleted while this was open, so nothing was kept."));
        QDialog::reject();
        return;
    }
    // Scripts keep running while the dialog is open: one may have deleted the area and made another under its ID. An
    // area that only had a name gets a serial once it has rooms, and is still the same area then
    const TArea* pArea = mpMap->mpRoomDB->getArea(mAreaId);
    if (mAreaSerial && (!pArea || pArea->serial() != mAreaSerial)) {
        //: Shown on OK when a script deleted the area and made another under its ID while the area properties dialog was open
        tellNothingWasKept(tr("The area was changed while this was open, so nothing was kept."));
        QDialog::reject();
        return;
    }
    std::optional<int> parentId;
    if (const QVariant data = mpParentList->currentData(); data.isValid()) {
        parentId = data.toInt();
    }
    if (const QString refusal = parentRefusal(parentId); !refusal.isEmpty()) {
        //: Title of the message saying why the area properties could not be kept
        QMessageBox::warning(this, tr("Area properties"), refusal);
        return;
    }
    mpMap->mpRoomDB->setAreaParent(mAreaId, parentId);
    QDialog::accept();
}

QString dlgAreaProperties::parentRefusal(const std::optional<int> parentId) const
{
    if (!parentId) {
        return {};
    }
    const QString name = mpParentList->currentText();
    const quint64 serial = mpParentList->currentData(scmSerialRole).toULongLong();
    const TArea* pParent = mpMap->mpRoomDB->getArea(*parentId);
    if (!mpMap->mpRoomDB->getAreaNamesMap().contains(*parentId) || (serial && (!pParent || pParent->serial() != serial))) {
        //: Why the parent area chosen could not be set; %1 is that area's name
        return tr("%1 was deleted while this was open, so it cannot be the parent area.").arg(name);
    }
    if (*parentId == mAreaId || mpMap->mpRoomDB->getAreaChildren(mAreaId, true).contains(*parentId)) {
        //: Why the parent area chosen could not be set; %1 is that area's name
        return tr("%1 was moved inside this area while this was open, so it cannot be its parent.").arg(name);
    }
    return {};
}

bool dlgAreaProperties::parentEdited() const
{
    return mpParentList && mpParentList->currentIndex() != mInitialParentIndex;
}

// Called only once the parent was changed: closing a dialog nobody changed loses nothing, and says nothing
void dlgAreaProperties::tellNothingWasKept(const QString& why)
{
    //: Title of the message saying why the area properties could not be kept
    QMessageBox::warning(this, tr("Area properties"), why);
}

void dlgAreaProperties::applyAreaPropertiesStyle()
{
    const uiDesign::ThemeTokens tokens = uiDesign::themeTokens();
    const QString shell = qsl("#areaPropertiesShell");
    const int contentHeight = uiDesign::inputContentHeight(mpShell);
    mpShell->setStyleSheet(qsl("QWidget#areaPropertiesShell { background-color: %1; } %2 QLabel { color: %3; } %2 QLabel#areaPropertiesExplorationHeading { color: %4; font-weight: bold; }")
                                   .arg(tokens.page.name(), shell, tokens.mutedText.name(), tokens.text.name())
                           + uiDesign::inputStyleSheet(tokens, contentHeight, shell) + uiDesign::buttonStyleSheet(tokens, contentHeight, shell));
    uiDesign::letPopupsTakeTheFieldsCorner(mpShell);
    uiDesign::keepClickFocusOffControls(mpShell);
}

// Under "follow the system" a system theme change emits no signal_appearanceChanged; the style or palette change Qt
// sends is the only notice
void dlgAreaProperties::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);
    if (mpShell && (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)) {
        applyAreaPropertiesStyle();
    }
}
