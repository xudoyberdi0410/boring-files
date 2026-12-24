# SPDX-FileCopyrightText: 2025 Kostiantin Korchuhanov <kostiantyn.korchanov@gmail.com>
# SPDX-FileCopyrightText: 2025 Méven Car <meven@kde.org>
#
# SPDX-License-Identifier: GPL-2.0-or-later

# movetonewfolderitemaction plugin

# VBD: other programs load this plugin too, so our window for the name is compiled into it instead of linking dolphinprivate.
kcoreaddons_add_plugin(movetonewfolderitemaction
    SOURCES movetonewfolderitemaction.cpp movetonewfolderitemaction.h
        ../vbdnewfilemenu.cpp ../vbdnewfilemenu.h ../vbdnamedialog.cpp ../vbdnamedialog.h ../vbdnames.cpp ../vbdnames.h
    INSTALL_NAMESPACE "kf6/kfileitemaction")
target_include_directories(movetonewfolderitemaction PRIVATE .. ${CMAKE_CURRENT_BINARY_DIR}/..)

target_link_libraries(movetonewfolderitemaction
    KF6::ColorScheme
    KF6::GuiAddons
    KF6::IconWidgets
    KF6::I18n
    KF6::KIOCore
    KF6::KIOWidgets
    KF6::KIOFileWidgets)

#hidefileitemaction plugin
kcoreaddons_add_plugin(hidefileitemaction
    SOURCES hidefileitemaction.cpp hidefileitemaction.h
    INSTALL_NAMESPACE "kf6/kfileitemaction")

target_link_libraries(hidefileitemaction
    KF6::CoreAddons
    KF6::I18n
    KF6::KIOCore
    KF6::KIOWidgets)

if(NOT WIN32)
    # setfoldericon plugin

    kcoreaddons_add_plugin(setfoldericonitemaction
        SOURCES setfoldericonitemaction.cpp setfoldericonitemaction.h ../dolphindebug.h ../dolphindebug.cpp
        INSTALL_NAMESPACE "kf6/kfileitemaction")

    target_link_libraries(setfoldericonitemaction
        KF6::I18n
        KF6::KIOCore
        KF6::KIOWidgets)
endif()

