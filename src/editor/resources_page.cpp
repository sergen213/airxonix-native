// Everything in the installation: tree with search and filter, preview, details, relations, diagnosis.
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <map>
#include <set>
#include "editor/pages.h"
#include "editor/widgets.h"

namespace airxonix::editor {
using formats::Item;
using formats::ItemType;
namespace {
constexpr int kId = Qt::UserRole;

class ResourcesPage final : public Page {
public:
    explicit ResourcesPage(Project& p) : Page(p) {
        search_ = new QLineEdit;
        search_->setPlaceholderText("Search names, files and details");
        search_->setClearButtonEnabled(true);
        filter_ = new QComboBox;
        filter_->addItem("All types", -1);
        for (int i = 0; i < formats::kItemTypes; ++i) filter_->addItem(text(formats::type_title(ItemType(i))), i);
        attention_ = new QCheckBox("Only with findings");
        tree_ = new QTreeWidget;
        tree_->setHeaderLabels({"Resource", "Size"});
        tree_->setUniformRowHeights(true);
        auto* left = new QWidget;
        auto* l = new QVBoxLayout(left);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(search_);
        auto* row = new QHBoxLayout;
        row->addWidget(filter_, 1);
        row->addWidget(attention_);
        l->addLayout(row);
        l->addWidget(tree_, 1);

        picture_ = new PictureView;
        channel_ = new QComboBox;
        channel_->addItems({"All channels", "Red", "Green", "Blue", "Brightness"});
        zoom_ = new QLabel;
        auto* fit = new QPushButton("Fit"), *one = new QPushButton("1:1"), *out = new QPushButton("−"), *in = new QPushButton("+");
        for (auto* b : {out, in}) b->setFixedWidth(34);
        out->setAccessibleName("Zoom out");
        in->setAccessibleName("Zoom in");
        pixel_ = new QLabel;
        auto* picture_page = new QWidget;
        auto* pl = new QVBoxLayout(picture_page);
        pl->setContentsMargins(0, 0, 0, 0);
        auto* bar = new QHBoxLayout;
        for (QWidget* w : std::initializer_list<QWidget*>{channel_, fit, one, out, in, zoom_}) bar->addWidget(w);
        bar->addStretch(1);
        bar->addWidget(pixel_);
        pl->addLayout(bar);
        pl->addWidget(picture_, 1);

        wave_ = new WaveView;
        play_ = new QPushButton("Play");
        auto* sound_page = new QWidget;
        auto* sl = new QVBoxLayout(sound_page);
        sl->setContentsMargins(0, 0, 0, 0);
        auto* sbar = new QHBoxLayout;
        sbar->addWidget(play_);
        sbar->addWidget(new QLabel("Click into the wave to start there"));
        sbar->addStretch(1);
        sl->addLayout(sbar);
        sl->addWidget(wave_, 1);

        note_ = new QLabel;
        note_->setAlignment(Qt::AlignCenter);
        note_->setWordWrap(true);
        preview_ = new QStackedWidget;
        for (QWidget* w : std::initializer_list<QWidget*>{note_, picture_page, sound_page}) preview_->addWidget(w);
        details_ = make_table({"Property", "Value"});
        relations_ = new QTreeWidget;
        relations_->setHeaderLabels({"Related to"});
        relations_->setToolTip("Double-click to go there");
        auto* lower = new QSplitter(Qt::Horizontal);
        lower->addWidget(details_);
        lower->addWidget(relations_);
        lower->setSizes({380, 260});
        auto* middle = new QSplitter(Qt::Vertical);
        middle->addWidget(preview_);
        middle->addWidget(lower);
        middle->setSizes({460, 260});

        findings_ = new QTreeWidget;
        findings_->setHeaderLabels({"Finding", "Text"});
        findings_->setRootIsDecorated(false);
        summary_ = new QLabel;
        auto* right = new QWidget;
        auto* rl = new QVBoxLayout(right);
        rl->setContentsMargins(0, 0, 0, 0);
        rl->addWidget(summary_);
        rl->addWidget(findings_);
        auto* column = new QSplitter(Qt::Vertical);
        column->addWidget(middle);
        column->addWidget(right);
        column->setSizes({640, 130});

        auto* all = new QSplitter;
        all->addWidget(left);
        all->addWidget(column);
        all->setSizes({330, 760});
        all->setStretchFactor(1, 1);
        auto* outer = new QVBoxLayout(this);
        outer->addWidget(all);

        connect(search_, &QLineEdit::textChanged, this, [this] { apply_filter(); });
        connect(filter_, &QComboBox::currentIndexChanged, this, [this] { apply_filter(); });
        connect(attention_, &QCheckBox::toggled, this, [this] { apply_filter(); });
        connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* i) { if (i) show_item(i->data(0, kId).toString()); });
        connect(channel_, &QComboBox::currentIndexChanged, this, [this](int i) { picture_->set_channel(PictureView::Channel(i)); });
        connect(fit, &QPushButton::clicked, this, [this] { picture_->set_zoom(0); });
        connect(one, &QPushButton::clicked, this, [this] { picture_->set_zoom(1); });
        connect(out, &QPushButton::clicked, this, [this] { picture_->set_zoom(picture_->shown_zoom() / 1.5); });
        connect(in, &QPushButton::clicked, this, [this] { picture_->set_zoom(picture_->shown_zoom() * 1.5); });
        connect(picture_, &PictureView::zoom_changed, this, [this] { show_zoom(); });
        connect(picture_, &PictureView::hovered, pixel_, &QLabel::setText);
        connect(play_, &QPushButton::clicked, this, [this] { if (player_.playing()) player_.stop(); else play(0); });
        connect(wave_, &WaveView::seek, this, [this](double f) { play(f); });
        connect(&player_, &Player::changed, this, [this] { wave_->set_position(player_.position()); play_->setText(player_.playing() ? "Stop" : "Play"); });
        connect(relations_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* i) { select(i->data(0, kId).toString()); });
        connect(findings_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* i) { select(i->data(0, kId).toString()); });
        connect(&project, &Project::catalog_changed, this, [this] { load(); });
        load();
    }
    bool open(const QString& id, QString& error) override {
        if (select(id)) return true;
        error = QString("There is no resource named %1.").arg(id);
        return false;
    }

private:
    void load() {
        player_.stop();
        const auto c = project.catalog();
        const std::string kept = current_;
        tree_->clear();
        rows_.clear();
        std::set<std::string> marked;
        for (const auto& d : c->diagnostics()) marked.insert(d.item);
        for (int t = 0; t < formats::kItemTypes; ++t) {
            auto* group = new QTreeWidgetItem(tree_, {text(formats::type_title(ItemType(t)))});
            group->setData(0, kId + 1, t);
            for (const Item& i : c->items()) {
                if (i.type != ItemType(t)) continue;
                auto* row = new QTreeWidgetItem(group, {text(i.name), i.size ? QString::number(i.size) : QString()});
                row->setTextAlignment(1, Qt::AlignRight);
                row->setData(0, kId, text(i.id));
                row->setToolTip(0, text(i.id));
                QString words = text(i.id) + ' ' + text(i.file);
                for (const auto& [k, v] : i.details) words += ' ' + text(v);
                row->setData(0, kId + 2, words);
                row->setData(0, kId + 3, marked.contains(i.id));
                if (!i.present) { row->setForeground(0, severity_colour(Severity::Error)); row->setText(0, text(i.name) + " (missing)"); }
                rows_[i.id] = row;
            }
        }
        findings_->clear();
        int errors = 0, warnings = 0;
        for (const auto& d : c->diagnostics()) {
            auto* row = new QTreeWidgetItem(findings_, {severity_text(d.severity), text(d.text)});
            row->setForeground(0, severity_colour(d.severity));
            row->setData(0, kId, text(d.item));
            errors += d.severity == Severity::Error;
            warnings += d.severity == Severity::Warning;
        }
        summary_->setText(QString("<b>%1</b> &nbsp; %2 resources, %3 errors, %4 warnings &nbsp; %5")
            .arg(c->edition().empty() ? "No installation" : text(c->edition()).toHtmlEscaped()).arg(c->items().size()).arg(errors).arg(warnings).arg(QString::fromStdString(project.game_dir().string()).toHtmlEscaped()));
        apply_filter();
        tree_->resizeColumnToContents(0);
        if (!select(QString::fromStdString(kept))) show_item({});
    }
    void apply_filter() {
        const QString words = search_->text().trimmed();
        const int type = filter_->currentData().toInt();
        for (int g = 0; g < tree_->topLevelItemCount(); ++g) {
            auto* group = tree_->topLevelItem(g);
            int shown = 0;
            for (int i = 0; i < group->childCount(); ++i) {
                auto* row = group->child(i);
                const bool on = (type < 0 || type == group->data(0, kId + 1).toInt()) && (words.isEmpty() || row->data(0, kId + 2).toString().contains(words, Qt::CaseInsensitive))
                    && (!attention_->isChecked() || row->data(0, kId + 3).toBool());
                row->setHidden(!on);
                shown += on;
            }
            group->setHidden(!shown);
            group->setText(1, QString::number(shown));
            group->setTextAlignment(1, Qt::AlignRight);
            group->setExpanded(!words.isEmpty() || type >= 0 || attention_->isChecked());
        }
    }
    bool select(const QString& id) {
        const auto it = rows_.find(id.toStdString());
        if (it == rows_.end()) return false;
        if (it->second->isHidden()) { search_->clear(); filter_->setCurrentIndex(0); attention_->setChecked(false); }
        tree_->setCurrentItem(it->second);
        tree_->scrollToItem(it->second);
        return true;
    }
    void show_item(const QString& id) {
        player_.stop();
        const auto c = project.catalog();
        const Item* i = c->find(id.toStdString());
        current_ = i ? i->id : "";
        relations_->clear();
        if (!i) { note_->setText(c->items().empty() ? "Choose an installation with File, Open installation." : "Select a resource."); preview_->setCurrentIndex(0); details_->setRowCount(0); return; }
        std::vector<std::pair<QString, QString>> rows{{"Identifier", id}, {"Type", text(formats::type_name(i->type))}};
        if (!i->file.empty()) rows.emplace_back("File", text(i->file));
        for (const auto& [k, v] : i->details) rows.emplace_back(text(k), text(v));
        fill_pairs(details_, rows);
        for (const auto& [title, list] : {std::pair{"Uses", &i->uses}, {"Used by", &i->used_by}}) {
            if (list->empty()) continue;
            auto* group = new QTreeWidgetItem(relations_, {QString("%1 (%2)").arg(title).arg(list->size())});
            for (const auto& other : *list) (new QTreeWidgetItem(group, {text(other)}))->setData(0, kId, text(other));
            group->setExpanded(list->size() <= 24);
        }
        std::string error;
        if (i->type == ItemType::Texture || i->type == ItemType::Bitmap || i->type == ItemType::Icon) {
            if (const auto p = c->picture(*i, error)) {
                picture_->set_picture(to_image(*p));
                picture_->set_zoom(0);
                show_zoom();
                preview_->setCurrentIndex(1);
                return;
            }
        } else if (i->type == ItemType::Sound || i->type == ItemType::Music || i->type == ItemType::Wave) {
            if (const auto s = c->sound(*i, error)) { wave_->set_sound(*s); preview_->setCurrentIndex(2); return; }
        }
        note_->setText(QString("<p><b>%1</b></p><p>%2</p>%3").arg(text(i->name).toHtmlEscaped(), text(formats::type_note(i->type)).toHtmlEscaped(),
            error.empty() ? "" : "<p>" + text(error).toHtmlEscaped() + "</p>"));
        preview_->setCurrentIndex(0);
    }
    void show_zoom() { zoom_->setText(QString("%1 %").arg(picture_->shown_zoom() * 100, 0, 'f', 0)); }
    void play(double from) {
        const auto c = project.catalog();
        const Item* i = c->find(current_);
        std::string why;
        QString error;
        const auto s = i ? c->sound(*i, why) : std::nullopt;
        if (s && !player_.play(*s, from, error)) Q_EMIT status("No sound device: " + error);
    }

    QLineEdit* search_;
    QComboBox *filter_, *channel_;
    QCheckBox* attention_;
    QTreeWidget *tree_, *relations_, *findings_;
    QTableWidget* details_;
    QStackedWidget* preview_;
    PictureView* picture_;
    WaveView* wave_;
    QPushButton* play_;
    QLabel *note_, *zoom_, *pixel_, *summary_;
    Player player_;
    std::map<std::string, QTreeWidgetItem*> rows_;
    std::string current_;
};
} // namespace
Page* make_resources_page(Project& p) { return new ResourcesPage(p); }
} // namespace airxonix::editor
