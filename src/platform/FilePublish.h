// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

class QString;

namespace engineer {

enum class PublishResult { Success, Conflict, Failure };
PublishResult publishNewFile(const QString &stage, const QString &destination);

} // namespace engineer
