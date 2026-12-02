//---------------------------------------------------------------------------

#include <vcl.h>
#pragma hdrstop

#include "SelAccount.h"
//---------------------------------------------------------------------------
#pragma package(smart_init)
#pragma link "RoundFormEx"
#pragma resource "*.dfm"
TDefAccForm *DefAccForm;
//---------------------------------------------------------------------------
__fastcall TDefAccForm::TDefAccForm(TComponent* Owner)
	: TForm(Owner)
{
	RoundFormEx->Lockbox = false;
}
//---------------------------------------------------------------------------
__fastcall TDefAccForm::TDefAccForm(TComponent* Owner, TAccountShowMode Mode)
	: TForm(Owner)
{
	RoundFormEx->Lockbox = false;
	ApplyShowMode( Mode );
}
//---------------------------------------------------------------------------
/// 依顯示模式隱藏不需要的項目，並調整控制項位置與視窗高度
void __fastcall TDefAccForm::ApplyShowMode( TAccountShowMode Mode )
{
	if( Mode == asmBoth )
		return;

	// 以設計時的版面計算間距
	int ButtonGap    = OKButton->Top - ( FUTComboBox->Top + FUTComboBox->Height );
	int BottomMargin = ClientHeight - ( OKButton->Top + OKButton->Height );

	TComboBox* VisibleCombo;
	if( Mode == asmStock )
	{
		Label1->Visible      = false;
		FUTComboBox->Visible = false;
		VisibleCombo = TSEComboBox;
	}
	else	// asmFutures：期貨項目移到證券項目原本的位置
	{
		Label2->Visible      = false;
		TSEComboBox->Visible = false;
		Label1->Top      = Label2->Top;
		FUTComboBox->Top = TSEComboBox->Top;
		VisibleCombo = FUTComboBox;
	}

	int ButtonTop = VisibleCombo->Top + VisibleCombo->Height + ButtonGap;

	// 先調整高度，再設定按鈕位置，避免按鈕的 akBottom 錨點又把按鈕移走
	ClientHeight = ButtonTop + OKButton->Height + BottomMargin;
	OKButton->Top     = ButtonTop;
	CancelButton->Top = ButtonTop;
}
//---------------------------------------------------------------------------
void __fastcall TDefAccForm::FormCreate(TObject *Sender)
{
   Application->NormalizeTopMosts();
   SetWindowPos( Handle, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE + SWP_NOMOVE + SWP_NOSIZE);
}
//---------------------------------------------------------------------------

