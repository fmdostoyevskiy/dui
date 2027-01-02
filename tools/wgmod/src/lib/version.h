/* The version of the library (src/lib), which a module states in wg_module.library: one made for another version stays
 * off, and the log and the options page say why. Major: something a module may use (ADDONS.md) was removed, or works or
 * is called differently; modules have to be looked at again. Minor: something was added. Requires u32 and text.h. */
#ifndef WGMOD_VERSION_H
#define WGMOD_VERSION_H

#define WG_LIBRARY_MAJOR 1
#define WG_LIBRARY_MINOR 0
#define WG_LIBRARY_AT(major,minor) ((u32)(major) << 16 | (minor))
#define WG_LIBRARY WG_LIBRARY_AT(WG_LIBRARY_MAJOR,WG_LIBRARY_MINOR)   /* for the modules that come with the library */

/* The release tag, from build.sh. */
#ifndef WG_VERSION
#define WG_VERSION "dev"
#endif

/* Whether a module made for that version works with this library: the same major version, and nothing newer. */
static int library_fits(u32 made_for)
{ return made_for >> 16 == WG_LIBRARY_MAJOR && (made_for & 0xFFFF) <= WG_LIBRARY_MINOR; }

static void library_text(sbuf *b, u32 version) { sb_u(b,version >> 16); sb_s(b,"."); sb_u(b,version & 0xFFFF); }

/* Why such a module stays off. */
static void library_misfit_text(sbuf *b, u32 made_for)
{
    if (!made_for) { sb_s(b,"it does not say which library version it was made for"); return; }
    sb_s(b,"it was made for library version "); library_text(b,made_for); sb_s(b,", this is "); library_text(b,WG_LIBRARY);
}

#endif
