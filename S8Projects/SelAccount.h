//---------------------------------------------------------------------------

#ifndef SelAccountH
#define SelAccountH
//---------------------------------------------------------------------------
#include <System.Classes.hpp>
#include <Vcl.Controls.hpp>
#include <Vcl.StdCtrls.hpp>
#include <Vcl.Forms.hpp>
#include "RoundFormEx.h"
//---------------------------------------------------------------------------
/// 帳號選擇視窗要顯示的項目
enum TAccountShowMode
{
	asmBoth = 0,	///< 同時顯示證券與期貨
	asmStock,		///< 只顯示證券
	asmFutures		///< 只顯示期貨
};
//---------------------------------------------------------------------------
class TDefAccForm : public TForm
{
__published:	// IDE-managed Components
	TButton *CancelButton;
	TButton *OKButton;
	TRoundFormEx *RoundFormEx;
	TLabel *Label1;
	TLabel *Label2;
	TComboBox *FUTComboBox;
	TComboBox *TSEComboBox;
	void __fastcall FormCreate(TObject *Sender);
private:	// User declarations
	void __fastcall ApplyShowMode( TAccountShowMode Mode );
public:		// User declarations
	__fastcall TDefAccForm(TComponent* Owner);
	__fastcall TDefAccForm(TComponent* Owner, TAccountShowMode Mode);
};
//---------------------------------------------------------------------------
extern PACKAGE TDefAccForm *DefAccForm;
//---------------------------------------------------------------------------
#endif
