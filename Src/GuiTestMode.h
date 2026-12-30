#pragma once

enum class GuiTestMode {
    Shell, ThumbnailLimit, DisplayReuse, SplitterRedraw, Redesign, SideRedraw,
    MyListTitle, MyListCategory, MyListRegistration, GridCaption, ViewerPolish,
    FolderRefresh, InformationTheme, Bookmark
};

int GuiShellTest(GuiTestMode mode);
