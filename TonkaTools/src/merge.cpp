#include "merge.hpp"
#include "fcb.hpp"
#include "ndb.hpp"
#include "logger.hpp"
#include "../../src/dunia_lzo.hpp"
#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <optional>
#include <unordered_map>
#include <utility>

namespace tonka {
namespace {
namespace fs = std::filesystem;
using fcb::Node;
using fcb::Field;
using Bytes = std::vector<uint8_t>;
using Text = std::string_view;

void require(bool ok, Text reason) {
    if (!ok) throw std::runtime_error(std::string(reason));
}

uint32_t number(Text value, int radix = 16) {
    uint32_t result{};
    const auto end = value.data() + value.size();
    auto [ptr, ec] = std::from_chars(value.data(), end, result, radix);
    require(ec == std::errc{} && ptr == end, "Invalid recipe number");
    return result;
}

Bytes bytes(Text value) {
    require(value.size() % 2 == 0, "Odd hex payload");
    Bytes data;
    data.reserve(value.size()/2);
    for (size_t i = 0; i < value.size(); i += 2)
        data.push_back(static_cast<uint8_t>(number(value.substr(i, 2))));
    return data;
}

Text take(Text& text, char separator) {
    auto at = text.find(separator);
    require(at != text.npos, "Incomplete recipe row");
    auto front = text.substr(0, at);
    text.remove_prefix(at + 1);
    return front;
}

struct Selector {
    uint32_t hash;
    std::optional<uint32_t> index;
    std::optional<Field> key;

    explicit Selector(Text part) : hash(number(part.substr(0, 8))) {
        require(part.size() >= 8, "Short object hash");
        if (part.size() == 8) return;
        if (part[8] == '#') index = number(part.substr(9), 10);
        else {
            require(part[8] == ':' && part.size() >= 18 && part[17] == '=', "Invalid key");
            key = Field{number(part.substr(9, 8)), bytes(part.substr(18))};
        }
    }

    bool matches(const Node& node) const {
        if (node.hash != hash) return false;
        if (!key) return true;
        return std::ranges::any_of(node.fields, [&](const Field& field) {
            return field.hash == key->hash && field.data == key->data;
        });
    }
};

// Resolve every pack against the same original tree. A deletion or insertion
// must never shift a lower-priority pack's sibling index or primary key.
struct Document {
    Node root;
    std::unordered_map<uint32_t, std::vector<Node*>> byHash;
    std::unordered_map<Node*, Node*> parent;
    void index(Node& node, Node* owner = nullptr) {
        byHash[node.hash].push_back(&node);
        parent.emplace(&node, owner);
        for (auto& child : node.children) index(child, &node);
    }

    std::vector<Node*> select(Text path) {
        if (path.empty()) return {&root};
        std::vector<Node*> found;
        bool first = true;
        while (!path.empty()) {
            auto part = path.contains('/') ? take(path, '/') : std::exchange(path, Text{});
            Selector match(part);
            std::vector<Node*> next;
            if (first) {
                uint32_t ordinal = 0;
                for (auto node : byHash[match.hash])
                    if (match.matches(*node) && (!match.index || ordinal++ == *match.index))
                        next.push_back(node);
                first = false;
            } else {
                for (auto node : found) {
                    uint32_t ordinal = 0;
                    for (auto& child : node->children)
                        if (match.matches(child) && (!match.index || ordinal++ == *match.index))
                            next.push_back(&child);
                }
            }
            // Some A3s omit a wrapper (e.g. AutoCross attachments). Only
            // bridge it when the exact key identifies one descendant.
            if (next.empty() && match.key && !found.empty()) {
                for (auto candidate : byHash[match.hash]) {
                    if (!match.matches(*candidate)) continue;
                    for (auto a = parent.at(candidate); a; a = parent.at(a)) {
                        if (std::ranges::find(found, a) == found.end()) continue;
                        require(next.empty(), "Ambiguous nested key");
                        next.push_back(candidate);
                        break;
                    }
                }
            }
            if (next.empty()) throw std::runtime_error(std::format("selector {} not found", part));
            found.swap(next);
        }
        return found;
    }
};

enum class Kind { Set, Append, Clear, Remove };
struct Change {
    Kind kind;
    std::string path;
    Field field{};
    Node added{};
};
struct Changes {
    bool fov = false;
    std::map<std::string,std::vector<Change>> targets;
};

// Template rows arrive depth-first. Only keep pointers along the current
// branch: growing a child vector invalidates pointers to its earlier siblings.
Changes parse(const fs::path& file) {
    std::ifstream in(file);
    std::string line;
    require(std::getline(in,line) && (line == "TTFCB1" || line == "TTFCB1-FOV"), "Unsupported recipe header");
    Changes result;
    result.fov = line == "TTFCB1-FOV";
    std::vector<std::pair<std::string, Node*>> branch;
    std::string previous;
    while (std::getline(in,line)) {
        Text text(line);
        std::string name(take(text, '\t'));
        auto path = take(text, '\t');
        auto op = take(text, '\t');
        require((name.ends_with(".fcb") || name.ends_with(".ndb")) && path.size() < 16384 &&
                std::ranges::count(path, '/') < 128, "Invalid recipe target");
        if (result.fov)
            require(name.ends_with(".ark.fcb") && path.size() == 8 && op.size() == 8, "Invalid FOV selector");
        if (name != previous) branch.clear();
        previous = name;
        auto& list = result.targets[name];
        if (op == "+") {
            require(text.empty(), "Unexpected insertion data");
            auto at = path.rfind('/');
            auto parent = at == Text::npos ? Text{} : path.substr(0,at);
            auto tail = path.substr(at + 1);
            require(tail.size() > 9 && tail[8] == '@' && number(tail.substr(9),10), "Invalid insertion");
            Node child{number(tail.substr(0,8)), {}, {}};
            Node* added;
            if (parent.contains('@')) {
                while (!branch.empty() && branch.back().first != parent) branch.pop_back();
                require(!branch.empty(), "Invalid template nesting");
                added = &branch.back().second->children.emplace_back(std::move(child));
            } else {
                branch.clear();
                added = &list.emplace_back(Change{Kind::Append, std::string(parent), {}, std::move(child)}).added;
            }
            branch.emplace_back(path, added);
        } else if (path.contains('@')) {
            while (!branch.empty() && branch.back().first != path) branch.pop_back();
            require(!branch.empty() && op.size() == 8, "Invalid template field");
            branch.back().second->fields.push_back({number(op),bytes(text)});
        } else {
            branch.clear();
            if (op == "!" || op == "-") {
                require(text.empty(), "Unexpected removal data");
                list.push_back({op == "!" ? Kind::Clear : Kind::Remove, std::string(path)});
            } else {
                require(op.size() == 8, "Invalid field hash");
                list.push_back({Kind::Set,std::string(path),{number(op),bytes(text)}});
            }
        }
    }
    require(in.eof() && !result.targets.empty(), "Invalid or empty recipe");
    return result;
}

Node load(const ArchiveEntry& asset, bool database) {
    std::ifstream in(asset.source,std::ios::binary);
    Bytes data(asset.storedSize);
    in.seekg(asset.offset);
    require(bool(in.read(reinterpret_cast<char*>(data.data()),data.size())), "Cannot read FCB");
    if (asset.compression) data = dunia::unpack(data,asset.size);
    return database ? ndb::decode(data) : fcb::decode(data);
}

// scubrah prepends one mission block. Keep the lighting pack's other managers
// and the original block order, even when there are no field recipes.
void addCampaignLoader(Node& root, const ArchiveEntry& source) {
    auto blocks = [](Node& tree) -> std::vector<Node>& {
        require(tree.hash == 0x503f8250, "Unknown campaign managers root");
        auto node = &tree;
        for (uint32_t key : {0x8293f8deu, 0xfc2949fau}) {
            require(std::ranges::count(node->children,key,&Node::hash) == 1, "Missing or ambiguous campaign managers");
            node = &*std::ranges::find(node->children,key,&Node::hash);
        }
        return node->children;
    };
    auto loader = [](const Node& node) {
        constexpr char name[] = "domino_loader";
        auto field = std::ranges::find(node.fields,1821506426u,&Field::hash);
        return node.hash == 0x2e8cbfca && field != node.fields.end() && std::ranges::equal(field->data,name);
    };
    auto original = load(source,false);
    auto& from = blocks(original);
    auto& to = blocks(root);
    require(!from.empty() && loader(from.front()) && std::ranges::none_of(to,loader), "Unexpected campaign loader");
    to.insert(to.begin(),std::move(from.front()));
}

struct Edits {
    std::map<uint32_t, std::pair<std::string,Bytes>> fields;
    std::vector<Node> added;
    std::string removed, cleared, touched;
};
using Pending = std::unordered_map<Node*, Edits>;

void materialize(Node& node, const Pending& pending) {
    // Visit children before moving or erasing anything referenced by the plan.
    const auto it = pending.find(&node);
    if (it == pending.end()) return;
    const auto& edits = it->second;
    if (!edits.cleared.empty()) node.children.clear();
    else {
        size_t kept = 0;
        for (auto& child : node.children) {
            auto change = pending.find(&child);
            if (change != pending.end() && !change->second.removed.empty()) continue;
            materialize(child,pending);
            if (&node.children[kept] != &child) node.children[kept] = std::move(child);
            ++kept;
        }
        node.children.resize(kept);
    }
    for (auto& [hash, write] : edits.fields) {
        auto field = std::ranges::find(node.fields,hash,&Field::hash);
        if (field == node.fields.end()) node.fields.push_back({hash,write.second});
        else field->data = write.second;
    }
    node.children.insert(node.children.end(),edits.added.begin(),edits.added.end());
}

struct Plan {
    Document doc;
    Pending pending;
    bool dirty = false;
    bool database = false;
};
struct Match {
    Plan* plan;
    Node* node;
    const Change* edit;
    const std::string* target;
};

struct Diagnostics {
    std::ofstream file;
    explicit Diagnostics(const fs::path& path) {
        file.exceptions(std::ios::badbit | std::ios::failbit);
        file.open(path, std::ios::noreplace);
    }
    void conflict(const std::string& message) {
        log::get("loader")->info("{}",message);
        file << message << '\n';
    }
    void skipped(const Recipe& recipe, const std::exception& e) {
        auto message = std::format("FCB: {} skipped: {}",recipe.pack,e.what());
        log::get("loader")->error("{}",message);
        file << message << '\n';
    }
};

bool applyRecipe(Diagnostics& diagnostics, const Recipe& recipe, const Changes& changes, std::map<uint64_t,Plan>& plans,
                 const std::map<uint64_t,ArchiveEntry>& sources, const MergePlan& merge) {
    std::vector<Match> matches;
    auto logger = log::get("loader");
    for (const auto& [target, edits] : changes.targets) {
        const auto hash = pathHash(target);
        if (auto owner = merge.wholeFiles.find(hash); owner != merge.wholeFiles.end() && owner->second < recipe.priority) {
            diagnostics.conflict(std::format("Conflict: higher priority file wins over {} ({})",recipe.pack,target));
            continue;
        }
        if (!sources.contains(hash)) throw std::runtime_error("Missing source: " + target);
        auto& plan = plans[hash];
        if (plan.doc.parent.empty()) {
            plan.database = target.ends_with(".ndb");
            plan.doc.root = load(sources.at(hash),plan.database);
            plan.doc.index(plan.doc.root);
        }
        for (const auto& edit : edits) {
            try {
                // FOV Scaler lists all weapon, vehicle and player archetypes
                // together. Each only has a subset of the six components.
                if (changes.fov && !plan.doc.byHash.contains(number(edit.path))) continue;
                for (auto node : plan.doc.select(edit.path)) {
                    if (changes.fov && std::ranges::find(node->fields,edit.field.hash,&Field::hash) == node->fields.end())
                        continue;
                    require(edit.kind != Kind::Remove || node != &plan.doc.root, "Cannot remove root");
                    matches.push_back({&plan,node,&edit,&target});
                }
            } catch (const std::exception& e) {
                throw std::runtime_error(target + " " + edit.path + ": " + e.what());
            }
        }
    }
    // Removing a branch and inserting its replacement form a single change.
    // Reject a conflicting structural recipe before publishing any of its rows.
    for (const auto& [plan,node,edit,target] : matches) {
        const auto& p = plan->pending;
        for (auto a = node; a; a = plan->doc.parent.at(a)) {
            auto it = p.find(a);
            if (it == p.end()) continue;
            const auto& prior = it->second;
            if (!prior.removed.empty() || (!prior.cleared.empty() && (a != node || edit->kind != Kind::Set)) ||
                (a == node && edit->kind == Kind::Remove && !prior.touched.empty()) ||
                (a == node && edit->kind == Kind::Clear && (!prior.added.empty() ||
                    std::ranges::any_of(node->children, [&](auto& child) { return p.contains(&child); }))))
                throw std::runtime_error("Structural conflict with " + prior.touched + " in " + *target);
        }
    }
    size_t writes = 0;
    std::map<std::pair<std::string,std::string>,size_t> conflicts;
    for (const auto& [plan,node,edit,target] : matches) {
        auto& dest = plan->pending[node];
        if (edit->kind == Kind::Set) {
            auto& [owner,data] = dest.fields[edit->field.hash];
            if (!owner.empty() && owner != recipe.pack) {
                if (data != edit->field.data)
                    ++conflicts[{owner,*target}];
                continue;
            }
            owner = recipe.pack;
            data = edit->field.data;
        } else if (edit->kind == Kind::Remove) dest.removed = recipe.pack;
        else if (edit->kind == Kind::Clear) dest.cleared = recipe.pack;
        else dest.added.push_back(edit->added);
        for (auto a = node; a; a = plan->doc.parent.at(a)) {
            auto& owner = plan->pending[a].touched;
            if (!owner.empty()) break;
            owner = recipe.pack;
        }
        plan->dirty = true;
        ++writes;
    }
    for (auto& [pair,count] : conflicts)
        diagnostics.conflict(std::format("Conflict: {} wins over {} ({} fields in {})",pair.first,recipe.pack,count,pair.second));
    logger->info("FCB: {} applied {} edits",recipe.pack,writes);
    return changes.fov && writes != 0;
}
} // namespace

void MergePlan::addSources(const fs::path& data, std::vector<fs::path>& inputs) {
    if (recipes.empty()) return;
    // patch_chn and selected whole-file packs are already in the loader's list.
    for (auto stem : {"patch_hd","patch","common","worlds/fcc_main/fcc_main","worlds/multicommon/multicommon"}) {
        auto file = data / stem;
        file += ".fat";
        if (!fs::exists(file)) continue;
        sources.push_back(file);
        inputs.push_back(file);
        inputs.push_back(file.replace_extension(".dat"));
    }
}

void MergePlan::apply(const fs::path& spool, std::vector<ArchiveEntry>& entries) const {
    if (recipes.empty() && !campaignManagers) return;
    Diagnostics diagnostics(spool.parent_path() / "fcb.log");
    std::map<uint64_t,Plan> plans;
    if (campaignManagers) plans.try_emplace(managers);
    std::map<uint64_t,ArchiveEntry> assets;
    std::vector<std::pair<const Recipe*,Changes>> parsed;
    for (auto& recipe : recipes) {
        try {
            auto changes = parse(recipe.file);
            for (auto& [target,_] : changes.targets) plans.try_emplace(pathHash(target));
            parsed.emplace_back(&recipe,std::move(changes));
        } catch (const std::exception& e) {
            diagnostics.skipped(recipe,e);
        }
    }
    for (auto& entry : entries)
        if (plans.contains(entry.hash)) assets[entry.hash] = entry;
    for (auto& source : sources) {
        if (assets.size() == plans.size()) break;
        for (auto& entry : readArchive(source))
            if (plans.contains(entry.hash)) assets.try_emplace(entry.hash, std::move(entry));
    }
    bool fov = false;
    for (auto& [recipe, changes] : parsed) {
        try { fov |= applyRecipe(diagnostics,*recipe,changes,plans,assets,*this); }
        catch (const std::exception& e) { diagnostics.skipped(*recipe,e); }
    }
    diagnostics.file.close();
    if (fov) {
        std::ofstream marker(spool.parent_path() / "fov.enabled", std::ios::noreplace);
        require(bool(marker), "Cannot save FOV profile");
    }
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(spool,std::ios::binary | std::ios::noreplace);
    for (auto& [hash,plan] : plans) {
        if (plan.dirty) materialize(plan.doc.root,plan.pending);
        if (hash == managers && campaignManagers) {
            if (!plan.dirty) plan.doc.root = load(assets.at(hash),false);
            addCampaignLoader(plan.doc.root,*campaignManagers);
        } else if (!plan.dirty) continue;
        auto bytes = plan.database ? ndb::encode(plan.doc.root) : fcb::encode(plan.doc.root);
        require(bytes.size() <= 0x3fffffff, "FCB exceeds DAT record limit");
        const auto size = static_cast<uint32_t>(bytes.size());
        entries.push_back({hash,spool,static_cast<uint64_t>(out.tellp()),size,size,0});
        out.write(reinterpret_cast<const char*>(bytes.data()),size);
    }
    out.close();
}
} // namespace tonka
