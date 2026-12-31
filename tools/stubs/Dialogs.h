#pragma once
#include <MacTypes.h>
void InitDialogs(void*);
#include <Quickdraw.h>
typedef WindowPtr DialogPtr;
short Alert(short, void*); void ParamText(const unsigned char*,const unsigned char*,const unsigned char*,const unsigned char*);
DialogPtr GetNewDialog(short, void*, WindowPtr);
void DisposeDialog(DialogPtr);
void ModalDialog(void*, short*);
