QT       += core gui

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

# optional: playing the cries in the GUI
qtHaveModule(multimedia) {
    QT += multimedia
    DEFINES += HAVE_MULTIMEDIA
}

CONFIG += c++17

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

SOURCES += \
    GUI/audioscanner.cpp \
    GUI/hexspin.cpp \
    GUI/mapscanner.cpp \
    GUI/pokemonscanner.cpp \
    GUI/trainerscanner.cpp \
    ROM/dataexporter.cpp \
    ROM/datcompiler.cpp \
    ROM/gbaimage.cpp \
    ROM/gbapalette.cpp \
    ROM/gbarom.cpp \
    ROM/mapexporter.cpp \
    ROM/maptorxio.cpp \
    ROM/offsetfinder.cpp \
    ROM/pokemonexporter.cpp \
    ROM/projectexporter.cpp \
    ROM/romanalysis.cpp \
    ROM/scriptextractor.cpp \
    ROM/soundexporter.cpp \
    ROM/tilesetexporter.cpp \
    ROM/townmap.cpp \
    ROM/trainerexporter.cpp \
    RXIO2/autotileset.cpp \
    RXIO2/factory.cpp \
    RXIO2/fileopener.cpp \
    RXIO2/parser.cpp \
    RXIO2/rxexception.cpp \
    RXIO2/writer.cpp \
    main.cpp \
    mainwindow.cpp

HEADERS += \
    GUI/audioscanner.h \
    GUI/guihelpers.h \
    GUI/hexspin.h \
    GUI/mapscanner.h \
    GUI/pokemonscanner.h \
    GUI/trainerscanner.h \
    ROM/dataexporter.h \
    ROM/datcompiler.h \
    ROM/gbaimage.h \
    ROM/gbapalette.h \
    ROM/gbarom.h \
    ROM/mapexporter.h \
    ROM/maptorxio.h \
    ROM/offsetfinder.h \
    ROM/pokemonexporter.h \
    ROM/projectexporter.h \
    ROM/romanalysis.h \
    ROM/romengine.h \
    ROM/essentialsnames.h \
    ROM/scriptextractor.h \
    ROM/soundexporter.h \
    ROM/tilesetexporter.h \
    ROM/townmap.h \
    ROM/trainerexporter.h \
    RXIO2/autotileset.h \
    RXIO2/factory.h \
    RXIO2/fileopener.h \
    RXIO2/parser.h \
    RXIO2/rxexception.h \
    RXIO2/writer.h \
    mainwindow.h

FORMS += \
    GUI/audioscanner.ui \
    GUI/mapscanner.ui \
    GUI/pokemonscanner.ui \
    GUI/trainerscanner.ui \
    mainwindow.ui

DISTFILES += \
    ROM/scriptcommands.inc

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
