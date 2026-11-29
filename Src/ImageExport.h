#pragma once
#include <windows.h>
#include <string>
bool ImageExportBusy();
void ShowImageContextMenu(POINT);
void PollImageExport();
bool CloseImageExport();
int ImageExportTest();
int SevenZipExportTest();

bool ImageExportDialogMessage(MSG*);

void ImageExportSaved(const std::wstring&,const std::wstring&);
