// Read-only inspector of the levels in the user's own program.exe.
#include <QLabel>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>
#include "editor/level_document.h"
#include "editor/level_panel.h"
#include "editor/pages.h"
#include "editor/widgets.h"

namespace airxonix::editor {
namespace {
constexpr int kIndex = Qt::UserRole;
class LevelsPage final : public Page {
public:
    explicit LevelsPage(Project& p) : Page(p), panel_(new LevelPanel(new MapView)) {
        tree_ = new QTreeWidget;
        tree_->setHeaderLabels({"Level", "Balls", "Goal"});
        tree_->setUniformRowHeights(true);
        tree_->setMinimumWidth(230);
        details_ = make_table({"Property", "Value"});
        findings_ = new QTreeWidget;
        findings_->setHeaderLabels({"Check", "Text"});
        findings_->setRootIsDecorated(false);
        auto* right = new QSplitter(Qt::Vertical);
        right->addWidget(details_);
        right->addWidget(findings_);
        right->setSizes({560, 140});
        auto* all = new QSplitter;
        all->addWidget(tree_);
        all->addWidget(panel_);
        all->addWidget(right);
        all->setSizes({230, 600, 390});
        all->setStretchFactor(1, 1);
        auto* outer = new QVBoxLayout(this);
        outer->addWidget(all, 1);
        auto* note = new QLabel("Read-only: these are the records in your own program.exe. Time, lives, bonuses, the player's start and the choice of pictures and music are in the game's code and the same for every level.");
        note->setWordWrap(true);
        outer->addWidget(note);
        connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* i) { if (i && i->data(0, kIndex).isValid()) show(size_t(i->data(0, kIndex).toInt())); });
        connect(panel_->map(), &MapView::hovered, this, &Page::status);
        connect(findings_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* i) {
            if (i->data(0, kIndex).isValid()) panel_->map()->show_point({i->data(0, kIndex).toFloat(), i->data(0, kIndex + 1).toFloat()});
        });
        connect(&project, &Project::catalog_changed, this, [this] { load(); });
        load();
    }
    bool open(const QString& name, QString& error) override { // "3/20", "level/3/20"
        const QString id = name.startsWith("level/") ? name : "level/" + name;
        for (size_t i = 0; i < rows_.size(); ++i)
            if (id == QString("level/%1/%2").arg(levels_[i].mode + 1).arg(levels_[i].number)) { tree_->setCurrentItem(rows_[i]); return true; }
        error = QString("There is no level %1. Levels are named by mode and number, such as 3/12.").arg(name);
        return false;
    }
    void show_3d() override { panel_->show_3d(); }

private:
    static CustomLevel as_level(const LevelRecord& r) { CustomLevel l; l.record = r; return l; }
    void load() {
        tree_->clear();
        rows_.clear();
        catalog_ = project.catalog();
        const Campaign& campaign = catalog_->campaign();
        levels_ = campaign_levels(campaign);
        panel_->set_catalog(catalog_);
        if (levels_.empty()) { panel_->map()->clear(); details_->setRowCount(0); findings_->clear(); return; }
        std::vector<QTreeWidgetItem*> groups;
        for (const CampaignMode& mode : campaign.modes) { groups.push_back(new QTreeWidgetItem(tree_, {text(mode.name)})); groups.back()->setExpanded(true); }
        for (size_t i = 0; i < levels_.size(); ++i) {
            const LevelRecord& r = campaign.records[levels_[i].record];
            auto* row = new QTreeWidgetItem(groups[levels_[i].mode], {QString("Level %1").arg(levels_[i].number), QString::number(r.soft_ball_count + r.hard_ball_count), QString::number(analyse(as_level(r)).goal)});
            for (const int c : {1, 2}) row->setTextAlignment(c, Qt::AlignRight);
            row->setData(0, kIndex, int(i));
            rows_.push_back(row);
        }
        for (const int c : {0, 1, 2}) tree_->resizeColumnToContents(c);
        tree_->setCurrentItem(rows_[0]);
    }
    void show(size_t index) {
        const CampaignLevel at = levels_[index];
        const LevelRecord& r = catalog_->campaign().records[at.record];
        const CustomLevel level = as_level(r);
        panel_->set_level(level);
        const FieldAnalysis& a = panel_->map()->analysis();
        const auto rover = [](int speed) { return speed ? QString("speed %1 = %2 cells per second").arg(speed).arg(double(float(speed) * rules::kRoverSpeedUnit), 0, 'f', 1) : QString("none"); };
        std::vector<std::pair<QString, QString>> rows{
            {"Level", QString("%1 %2, record %3").arg(text(catalog_->campaign().modes[at.mode].name)).arg(at.number).arg(at.record)}, {"Field", "64 x 64 cells, the outermost ones filled"},
            {"Ground at the start", QString("%1 cells filled, %2 open").arg(a.filled_count).arg(a.open_count)}, {"Goal", QString("%1 cells are 100 percent").arg(a.goal)},
            {"Time limit", QString("%1 of 1.024 s").arg(rules::kOriginalTimeLimit)}, {"Player starts at", QString("cell %1, %2").arg(rules::kOriginalStart.x).arg(rules::kOriginalStart.z)},
            {"Soft balls", QString::number(r.soft_ball_count)}, {"Hard balls", r.hard_ball_count ? QString("%1, they break filled cells").arg(r.hard_ball_count) : QString("0")}, {"Ball speed", QString("%1 cells per second").arg(r.ball_speed)},
            {"Ball places", QString("at random, %1 cells are possible for the first").arg(a.ball_places.count())}, {"Mines", QString("%1, %2 cells per second").arg(r.mine_count).arg(r.mine_speed)}, {"Mines start at", "cell 32, 65, one after the other"},
            {"Chaser", rover(r.chaser_speed)}, {"Digger", rover(r.digger_speed)}};
        int n = 0;
        for (const Obstacle& o : obstacles_of(r)) rows.emplace_back(QString("Obstacle %1").arg(++n), QString("%1 at %2, %3, %4 %5").arg(o.shape == ObstacleShape::Circle ? "circle" : "square").arg(o.centre_x).arg(o.centre_z).arg(o.shape == ObstacleShape::Circle ? "radius" : "half side").arg(o.half_size));
        rows.emplace_back("Bonuses", "one of each kind at random places: score, time, slow, accelerator and surprise after 9 to 25 s; life after many captured cells");
        rows.emplace_back("Pictures", "one of twelve sets, by chance");
        rows.emplace_back("Light", "from the front left above: azimuth 45°, elevation 45°, strength 0.8, ambient 0.2");
        fill_pairs(details_, rows);
        findings_->clear();
        for (const Problem& p : validate(level)) {
            if (p.code == "name") continue;
            auto* row = new QTreeWidgetItem(findings_, {severity_text(p.severity), text(p.text)});
            row->setForeground(0, severity_colour(p.severity));
            row->setToolTip(1, text(p.text));
            if (p.where) { row->setData(0, kIndex, p.where->x); row->setData(0, kIndex + 1, p.where->z); }
        }
        if (!findings_->topLevelItemCount()) new QTreeWidgetItem(findings_, {"Good", "All checks passed"});
    }
    std::shared_ptr<const formats::Catalog> catalog_;
    std::vector<CampaignLevel> levels_;
    LevelPanel* panel_;
    QTreeWidget *tree_, *findings_;
    QTableWidget* details_;
    std::vector<QTreeWidgetItem*> rows_;
};
} // namespace
Page* make_levels_page(Project& p) { return new LevelsPage(p); }
} // namespace airxonix::editor
