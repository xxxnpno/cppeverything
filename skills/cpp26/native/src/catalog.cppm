export module cppe.catalog;
import std;
import cppe.common;

export namespace cppe {
auto catalog(const Context& context, const Json& document) -> Json {
    Json result = Json::object();
    for (const auto& entry : document.at("features").as_array()) {
        const auto name = entry.at("id").get<std::string>();
        const auto source =
            context.skill / "assets/probes" / path_from(entry.at("recipe").get<std::string>());
        if (result.contains(name) || !fs::is_regular_file(source) ||
            !within(source, context.skill / "assets/probes")) {
            throw std::invalid_argument("Duplicate feature or invalid recipe: " + name);
        }
        result[name] = entry;
    }
    return result;
}
auto catalog(const Context& context) -> Json {
    return catalog(context, read_json(context.skill / "references/features.json"));
}
auto feature_flags(const Json& recipes, const Strings& required) -> Strings {
    Strings flags;
    for (const auto& name : required) {
        const auto found = recipes.find(name);
        if (!found) {
            throw std::invalid_argument("Unknown required feature: " + name);
        }
        const auto values = found->at("flags").get<Strings>();
        flags.insert(flags.end(), values.begin(), values.end());
    }
    return unique(std::move(flags), true);
}
auto feature_search(const Context& context, std::string_view query, bool source) -> Json {
    Strings terms;
    std::istringstream words(lower(std::string(query)));
    for (std::string term; words >> term;) {
        terms.push_back(std::move(term));
    }
    Json matches = Json::array();
    const auto document = read_json(context.skill / "references/features.json");
    const auto recipes = catalog(context, document);
    for (const auto& [name, entry] : recipes.items()) {
        const auto searchable = lower(name + ' ' + entry.at("title").get<std::string>() + ' ' +
                                      entry.at("use_when").get<std::string>() + ' ' +
                                      join(entry.at("keywords").get<Strings>(), " "));
        if (!std::ranges::all_of(
                terms, [&](const auto& term) -> bool { return searchable.find(term) != searchable.npos; })) {
            continue;
        }
        auto item = entry;
        const auto path = context.skill / "assets/probes" / path_from(item.at("recipe").get<std::string>());
        item["recipe_path"] = path_text(path);
        if (source) {
            item["source"] = read_text(path);
        }
        matches.push_back(std::move(item));
    }
    return {{"schema_version", 1},
            {"research_date", document.at("research_date")},
            {"features", std::move(matches)},
            {"note", "Catalog entries describe exact recipes. Only compiler probes establish availability."}};
}
}
