#ifndef FM_ACTION_ARTWORK_H
#define FM_ACTION_ARTWORK_H

struct FM_ActionDecl;

enum FM_ArtworkRole {
    FM_ARTWORK_MENU = 1,
    FM_ARTWORK_Q = 2,
    FM_ARTWORK_Q_BADGE = 3,     /* the action itself only */
};

struct FM_ActionArtworkDeclaration {
    const struct FM_ActionDecl *action;
    const char *option;          /* null: the action itself */
    unsigned int role;
    unsigned int resource;      /* artwork id, as FM_Icon.value */
};

#define FM_ACTION_ARTWORK(name) const struct FM_ActionArtworkDeclaration name \
    __attribute__((used, aligned(__alignof__(struct FM_ActionArtworkDeclaration)), section(".fm.action_artwork")))

#endif
