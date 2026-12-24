// Read-only inspector of the 80 levels in the user's own executable.
#include <QLabel>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>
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
        tree_->setHeaderLabels({"Level", "Fruit needed"});
        tree_->setUniformRowHeights(true);
        tree_->setMinimumWidth(250);
        details_ = make_table({"Property", "Value"});
        findings_ = new QTreeWidget;
        findings_->setHeaderLabels({"Check", "Text"});
        findings_->setRootIsDecorated(false);
        auto* right = new QSplitter(Qt::Vertical);
        right->addWidget(details_);
        right->addWidget(findings_);
        right->setSizes({560, 160});
        auto* all = new QSplitter;
        all->addWidget(tree_);
        all->addWidget(panel_);
        all->addWidget(right);
        all->setSizes({220, 600, 400});
        all->setStretchFactor(1, 1);
        auto* outer = new QVBoxLayout(this);
        outer->addWidget(all, 1);
        outer->addWidget(new QLabel("Read-only: these are the records in your own AirXonix.exe. Start, exit, time limit and size of the field are fixed in the game's code and equal in every level."));
        connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* i) { if (i && i->data(0, kIndex).isValid()) show(size_t(i->data(0, kIndex).toInt())); });
        connect(panel_->map(), &MapView::hovered, this, &Page::status);
        connect(findings_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* i) {
            if (i->data(0, kIndex).isValid()) panel_->map()->show_point({i->data(0, kIndex).toFloat(), i->data(0, kIndex + 1).toFloat()});
        });
        connect(&project, &Project::catalog_changed, this, [this] { load(); });
        load();
    }
    bool open(const QString& name, QString& error) override { // "jungle/20", "level/jungle/20"
        const QString id = name.startsWith("level/") ? name : "level/" + name;
        const auto all = campaign_levels();
        for (size_t i = 0; i < all.size() && i < rows_.size(); ++i)
            if (id == QString("level/%1/%2").arg(QString(all[i].mode->name).toLower()).arg(all[i].number)) { tree_->setCurrentItem(rows_[i]); return true; }
        error = QString("There is no level %1.").arg(name);
        return false;
    }
    void show_3d() override { panel_->show_3d(); }

private:
    void load() {
        tree_->clear();
        rows_.clear();
        const auto c = project.catalog();
        panel_->set_catalog(c);
        if (c->records().empty()) { panel_->map()->clear(); details_->setRowCount(0); findings_->clear(); return; }
        QTreeWidgetItem* group = nullptr;
        const ModeInfo* mode = nullptr;
        const auto all = campaign_levels();
        for (size_t i = 0; i < all.size(); ++i) {
            if (all[i].mode != mode) { mode = all[i].mode; group = new QTreeWidgetItem(tree_, {mode->name}); group->setExpanded(true); }
            auto* row = new QTreeWidgetItem(group, {QString("Level %1").arg(all[i].number), QString::number(fruits_needed(c->records()[all[i].record].requiredLength))});
            row->setTextAlignment(1, Qt::AlignRight);
            row->setData(0, kIndex, int(i));
            rows_.push_back(row);
        }
        tree_->resizeColumnToContents(0);
        tree_->resizeColumnToContents(1);
        tree_->setCurrentItem(rows_[0]);
    }
    void show(size_t index) {
        const auto c = project.catalog();
        const CampaignLevel at = campaign_levels()[index];
        const LevelRecord& r = c->records()[at.record];
        CustomLevel level;
        level.record = r;
        level.distant_camera = at.mode->distant_camera;
        panel_->set_level(level);
        const LevelMap& m = panel_->map()->analysis();
        const auto n = [](auto v) { return QString::number(v); };
        std::vector<std::pair<QString, QString>> rows{
            {"Level", QString("%1 %2, record %3").arg(at.mode->name).arg(at.number).arg(at.record)}, {"Camera", at.mode->distant_camera ? "distant, keys give directions" : "close, keys turn the snake"},
            {"Field", QString("clearing of radius %1; walls on 20 x 20 cells of %2").arg(rules::kClearingRadius).arg(rules::kCell)},
            {"Start", "0.5, 0.3, heading north to the exit"}, {"Length at start", n(rules::kStartLength)},
            {"Required length", QString("%1, reached after %2 fruit without losses").arg(r.requiredLength / 10.0).arg(fruits_needed(r.requiredLength))},
            {"Speed", "0.03 cruising, 0.06 at most"}, {"Time limit", QString("%1 s, dusk from 73.7 s").arg(rules::kTimeLimit, 0, 'f', 1)},
            {"Apples", n(r.appleCount)}, {"Cherries", n(r.cherryCount)}, {"Mushrooms", n(r.mushroomCount)}, {"Stones", n(points(r.stones).size())}, {"Stumps", n(points(r.stumps).size())}, {"Wall blocks", n(m.wall_blocks)},
            {"Forest monsters", n(r.monsterCount)}, {"Wasps", n(r.waspCount)}, {"Thieves", n(r.thiefCount)}, {"Spiders", n(r.spiderCount)}, {"Beetles", n(r.beetleCount)}, {"Butterflies", n(r.butterflyCount)},
            {"Bonus", r.bonusKind == 0 ? QString("none") : QString("%1, speed %2").arg(r.bonusKind == 1 ? "life" : r.bonusKind == 2 ? "time" : "score").arg(r.bonusCrawlSpeed)},
            {"Key", QString("brought by the courier; crawls at speed %1").arg(r.keyCrawlSpeed)}, {"Exit", "north gate, x 0.48 to 0.52, z above 0.68"}, {"Weather", r.thunderstorm ? "thunderstorm: blue light 20 of 255" : "clear"}};
        if (const auto& names = c->texture_names())
            for (const TextureSlot& s : texture_slots())
                if (r.*s.value < s.count) rows.emplace_back(QString("Picture: %1").arg(s.field), text(((*names).*s.names)[r.*s.value]));
        rows.emplace_back("Exit reachable", m.exit_reachable ? "yes" : "no");
        rows.emplace_back("Ground for items", QString("%1 square units, %2 % closed off").arg(m.spawn_area, 0, 'f', 4).arg(m.spawn_area > 0 ? 100 * m.enclosed_area / m.spawn_area : 0, 0, 'f', 1));
        rows.emplace_back("Wall mesh", QString("%1 vertices, %2 for shadows").arg(m.wall_vertices).arg(m.shadow_vertices));
        fill_pairs(details_, rows);
        findings_->clear();
        for (const Problem& p : validate(r)) {
            auto* row = new QTreeWidgetItem(findings_, {severity_text(p.severity), text(p.text)});
            row->setForeground(0, severity_colour(p.severity));
            row->setToolTip(1, text(p.text));
            if (p.where) { row->setData(0, kIndex, p.where->x); row->setData(0, kIndex + 1, p.where->z); }
        }
        if (!findings_->topLevelItemCount()) new QTreeWidgetItem(findings_, {"Good", "All checks passed"});
    }
    LevelPanel* panel_;
    QTreeWidget *tree_, *findings_;
    QTableWidget* details_;
    std::vector<QTreeWidgetItem*> rows_;
};
} // namespace
Page* make_levels_page(Project& p) { return new LevelsPage(p); }
} // namespace airxonix::editor
