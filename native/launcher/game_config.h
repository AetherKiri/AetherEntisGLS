#pragma once

#include <filesystem>
#include <cstdint>
#include <optional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include "io/game_files.h"

namespace SSystem { class SFileOpener; }

namespace entis::launcher {

struct FontSpec {
    std::string path;    // UTF-8; SDK virtual lookup path or storage://game URI.
    std::string family;  // Configured name/alias; empty means the font's own family.
};

struct FontAlias {
    std::string alias;
    std::string source;
};

struct GameLaunchConfig {
    enum class Runtime { Cotopha, WitchWizard };
    Runtime runtime = Runtime::Cotopha;
    std::filesystem::path gameDirectory;
    io::ReadOnlyFiles packagedFiles;
    // Optional host-owned, read-only resource layer. Never used for saves.
    std::shared_ptr<SSystem::SFileOpener> resourceOverrides;
    std::string fontOverride;
    std::string fallbackFont; // Optional host-packaged face for absent system fonts.
    std::string normalizedXml;
    std::string entryScript;
    std::string title;
    std::string gameId;
    // Migration only: 0.3.0 included XML psb_key in generated identity. The
    // current identity never depends on a decoding setting. Empty if unchanged.
    std::string previousGameId;
    bool explicitGameId = false;
    std::string compatibilityProfile; // Empty is the generic runtime.
    std::string configSource;
    std::optional<std::uint32_t> psbKey;
    std::vector<FontSpec> openTypeFonts;
    // Optional loose fonts discovered by the embedding host, after identity
    // calculation. Explicit XML faces retain precedence; invalid extras warn.
    std::vector<std::string> bundledFonts;
    // Dependency order: target aliases precede their users. Filters are absent
    // from normalizedXml and must be registered after openTypeFonts.
    std::vector<FontAlias> fontAliases;
    std::vector<std::string> warnings;
};

class ConfigError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Reads configuration, never executes the game's Windows executable. Selection:
// explicitConfig, entis-launcher.xml, cotopha.xml, then one distinct valid EXE IDR_COTOMI
// (including intact PEs in its overlay), then verified script.noa/script.csx.
// For matching EXE stems, prefer Simplified Chinese, then Traditional, then the base.
// explicitConfig may name XML or an EXE inside gameDir. This discovers legacy
// Cotopha .csx and positively identified native WitchWizard xscript applications.
// Safe before SDK/SDL initialization; uses the SDK's standalone ERISAN decoder
// and a bounded XML subset, without starting the VM or graphics.
GameLaunchConfig DiscoverGame(const std::filesystem::path& gameDir,
                              const std::filesystem::path& explicitConfig = {});

// Also used for a positively identified compatibility profile's configuration.
// No automatic profile selection occurs in this function.
GameLaunchConfig NormalizeGameConfig(const std::filesystem::path& gameDir,
                                     const std::string& xml,
                                     const std::string& source);

} // namespace entis::launcher
