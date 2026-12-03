#include "TNewOrderMessage.h"
//---------------------------------------------------------------------------
TNewOrderMessage::TNewOrderMessage( void )
:TBaseMessage( )
,FMarketDataSource( "999" )
,FExchangeCode( "TAIFEX" )
,FTSEOrderType( "0" )
,FTSEExchangeCode( "0" )
,FTSETradeKind( "2" )
,FTSEObjectBroker( "0000" )
,FIBNO( "" )
,FPrice( 0.0 )
,FStopPx( 0.0 )
,FOrderQty( 0 )
,FStockSeqNo( 0 )
,FDayTrade( 0 )
,FOrderType( nsOrderMessageDefine::otLimit )
,FSide( nsOrderMessageDefine::sNone )
,FTimeInForce( nsOrderMessageDefine::tifNone )
,FPositionEffect( nsOrderMessageDefine::peOpen )
,FCombHedgeFlag( nsOrderMessageDefine::hfSpeculation )
,FOrderSource( nsOrderMessageDefine::osDedicatedLine )
,FTradingSessionID( nsOrderMessageDefine::tsAuto )
,FExpireDate( "" )
,FToMarketOrderIfOpen( FALSE )
{
    SetMessageType( nsOrderMessageDefine::mtNew );
}
//---------------------------------------------------------------------------
TNewOrderMessage::~TNewOrderMessage( void )
{
    UFC::Int32 item_count = FOrderAttributes.ItemCount();
    for (UFC::Int32 i = 0; i < item_count; ++i)
        delete FOrderAttributes.GetItem(i);
}
//---------------------------------------------------------------------------
void TNewOrderMessage::SetPositionEffect( nsOrderMessageDefine::PositionEffectEnum Value )
{
    if( Value == nsOrderMessageDefine::peDayTrade )
        SetDayTrade( true );
    else
        SetDayTrade( false );
    FPositionEffect = Value;
}
//---------------------------------------------------------------------------
void TNewOrderMessage::SetMarketDataSource( const char* Value )
{
    FMarketDataSource = Value;
    FMarketDataSource.PadThis( 3, '9' );
}
//---------------------------------------------------------------------------
void TNewOrderMessage::SetAttribute(const char* Key, const char* Value)
{
    UFC::AnsiString attr_name = Key;    

    if (FOrderAttributes.IsExists(attr_name))
    {
        delete FOrderAttributes.GetObjectByKey(attr_name);
        FOrderAttributes.DeleteByKey(attr_name);
    }
    FOrderAttributes.Add(attr_name, new UFC::AnsiString(Value));
}
//---------------------------------------------------------------------------
BOOL TNewOrderMessage::GetAttribute( UFCType::Int32 index, UFC::AnsiString& key, UFC::AnsiString& value )
{
    UFC::AnsiString* p_value = NULL;
    if (!FOrderAttributes.GetItem(index, key, p_value))
        return FALSE;
    value = *p_value;
    return TRUE;
}
//---------------------------------------------------------------------------
static BOOL IsValidDecimalFormat(const char* decimal_value)
{
    // Note: assume decimal_value is not NULL pointer and decimal_value[0] is not 0
    size_t len = strlen(decimal_value);
    int n_dot = 0;
    for(size_t i=0; i<len; ++i)
    {
        char ith_digit = decimal_value[i];
        if ( ith_digit == '.')
        {
            if (0 == i || len-1 == i || n_dot != 0 )
                return FALSE;
            ++n_dot;
            continue;
        }
        else if ( ith_digit < '0' || ith_digit > '9')
            return FALSE;
    }
    
    return TRUE;
}
//---------------------------------------------------------------------------
// mutaully exclusive table about stop order setting
// Acronym
//    SL: stop_loss 
//   TSL: trailing_stop_loss
//  SLDO: stop_loss_direct_order
//    TP: take_profit
//   TTP: trailing_take_profit
//  TMIO: to_mark_order_if_open
//  'x' mean mutauly excludive
//        | SL   | TSL | SLDO | TP   | TTP | TMIO |
//    --------------------------------------------- 
//    SL  |      |  x  |  x   |  OCO |  x  |  x   |
//    --------------------------------------------- 
//   TSL  |  x   |     |  x   |  x   |  x  |  x   |  
//    --------------------------------------------- 
//  SLDO  |  x   |  x  |      |  x   |  x  |  x   |
//    --------------------------------------------- 
//    TP  |  OCO |  x  |  x   |      |  x  |  x   |
//    --------------------------------------------- 
//   TTP  |  x   |  x  |  x   |  x   |     |  x   |
//    --------------------------------------------- 
//  TMIO  |  x   |  x  |  x   |  x   |  x  |      |
//    ---------------------------------------------
//---------------------------------------------------------------------------
BOOL TNewOrderMessage::SetStopLoss(BOOL isTrailingStop, UFCType::Int32 ticks, const char* StopPrice, const char* OrderPrice)
{
    FStopOrderError = "";
    
    if (StopPrice && StopPrice[0] && !IsValidDecimalFormat(StopPrice))
    {
        FStopOrderError = "invalid StopPrice value format.";
        return FALSE;
    }
    
    if (OrderPrice && OrderPrice[0] && !IsValidDecimalFormat(OrderPrice))
    {
        FStopOrderError = "invalid OrderPrice value format.";
        return FALSE;
    }
    
    if (isTrailingStop)
    {
        if (!ticks)
        {
            FStopOrderError = "Ticks shouldn't be 0 for trailing stop!";
            return FALSE;
        }

        FStopLossSetting.AppendPrintf("ts=1&ticks=%d", ticks);
        FTakeProfitSetting.SetLength(0);
    }
    else
    {
        if (!ticks) // ticks == 0
        {
            if (!StopPrice || !StopPrice[0])
            {
                FStopOrderError = "Either ticks or stop price is required!";
                return FALSE;
            }

            FStopLossSetting.AppendPrintf("spx=%s", StopPrice);
        }
        else
        {
            FStopLossSetting.AppendPrintf("ticks=%d", ticks);
        }
    }

    if (OrderPrice && OrderPrice[0])
        FStopLossSetting.AppendPrintf("&px=%s", OrderPrice);

    // clear the setting stop loss direct order
    FNewOrderIfMatchSetting.SetLength(0);
    FToMarketOrderIfOpen = false;

    return TRUE;    
}
//---------------------------------------------------------------------------
BOOL TNewOrderMessage::SetTakeProfit(BOOL isTrailingStop, UFCType::Int32 ticks, const char* StopPrice, const char* OrderPrice)
{
    FStopOrderError = "";
    
    if (StopPrice && StopPrice[0] && !IsValidDecimalFormat(StopPrice))
    {
        FStopOrderError = "invalid StopPrice value format.";
        return FALSE;
    }
    
    if (OrderPrice && OrderPrice[0] && !IsValidDecimalFormat(OrderPrice))
    {
        FStopOrderError = "invalid OrderPrice value format.";
        return FALSE;
    }
    
    if (isTrailingStop)
    {
        if (!ticks)
        {
            FStopOrderError = "Ticks shouldn't be 0 for trailing stop!";
            return FALSE;
        }

        FTakeProfitSetting.AppendPrintf("ts=1&ticks=%d", ticks);
        FStopLossSetting.SetLength(0);
    }
    else
    {
        if (!ticks) // ticks == 0
        {
            if (!StopPrice || !StopPrice[0])
            {
                FStopOrderError = "Either ticks or stop price is required!";
                return FALSE;
            }

            FTakeProfitSetting.AppendPrintf("spx=%s", StopPrice);
        }
        else
        {
            FTakeProfitSetting.AppendPrintf("ticks=%d", ticks);
        }        
    }
    
    if (OrderPrice && OrderPrice[0])
        FTakeProfitSetting.AppendPrintf("&px=%s", OrderPrice);
    
    FNewOrderIfMatchSetting.SetLength(0);
    FToMarketOrderIfOpen = false;

    return TRUE;
}
//---------------------------------------------------------------------------
BOOL  TNewOrderMessage::SetTakeProfitDirectOrderTicks(int ticks)
{
    FToMarketOrderIfOpen = false;

    FStopLossSetting.SetLength(0);
    FTakeProfitSetting.SetLength(0);
    FNewOrderIfMatchSetting.Printf("ticks=%d", ticks);

    return TRUE;
}
//---------------------------------------------------------------------------
BOOL TNewOrderMessage::SetTakeProfitDirecOrderPrice(const char* price)
{
    if (!IsValidDecimalFormat(price))
        return FALSE;

    FToMarketOrderIfOpen = false;
    FStopLossSetting.SetLength(0);
    FTakeProfitSetting.SetLength(0);
    FNewOrderIfMatchSetting.Printf("px=%s", price);
    return TRUE;
}
//---------------------------------------------------------------------------
const char* TNewOrderMessage::GetStopOrderSetting()
{
    // the format of StopOrder Setting
    // [stop loss setting] ; [take profit setting] ; [new order if match setting] ; [mio=[0|1]] ; [user_data] ;
    if (FStopLossSetting.IsEmpty() && 
        FTakeProfitSetting.IsEmpty() && 
        FNewOrderIfMatchSetting.IsEmpty() && 
        !FToMarketOrderIfOpen)
        return "";
    
    if (!FStopLossSetting.IsEmpty())
        FStopOrderSetting = FStopLossSetting;
    FStopOrderSetting += ";";
    
    if (!FTakeProfitSetting.IsEmpty())
        FStopOrderSetting += FTakeProfitSetting;
    FStopOrderSetting += ";";
    
    if (!FNewOrderIfMatchSetting.IsEmpty())
        FStopOrderSetting += FNewOrderIfMatchSetting;
    FStopOrderSetting += ";";
    
    // limit order -> market order if market open
    if (FToMarketOrderIfOpen)
        FStopOrderSetting += "mio=1;";
    else
        FStopOrderSetting += "mio=0;";

    if (!FStopOrderUserData.IsEmpty())
        FStopOrderSetting += FStopOrderUserData;
    FStopOrderSetting += ";";

    return FStopOrderSetting.c_str();
}
//---------------------------------------------------------------------------
const char* TNewOrderMessage::GetStopOrderError()
{
    if (FStopOrderError.IsEmpty())
        return "";
    return FStopOrderError.c_str();
}
//---------------------------------------------------------------------------
void TNewOrderMessage::ToMarketOrderIfOpen(BOOL yes_no)
{
    FToMarketOrderIfOpen = yes_no;
    if (FToMarketOrderIfOpen)
    {
        FStopLossSetting.SetLength(0);
        FTakeProfitSetting.SetLength(0);
        FNewOrderIfMatchSetting.SetLength(0);
    }
}
//---------------------------------------------------------------------------
void TNewOrderMessage::SetStopOrderUserData(const char* user_defined)
{
    FStopOrderUserData.SetLength(0);
    if (!user_defined || !user_defined[0])
        return;

    size_t length = strlen(user_defined);
    for (size_t i= 0; i < length; ++i)
    {
        char a = user_defined[i];
        if (a == ';')
            FStopOrderUserData.AppendPrintf("%3B");
        else if (a == '%')
            FStopOrderUserData.AppendPrintf("%25");
        else
            FStopOrderUserData.AppendPrintf("%c", a);
    }
}
//---------------------------------------------------------------------------
nsOrderMessageDefine::TradingSessionIDEnum TNewOrderMessage::GetTradingSessionID( void )
{
    if( GetMarket( ) == nsOrderMessageDefine::mTWFutures || GetMarket( ) == nsOrderMessageDefine::mTWOptions )
    {
        switch( FTradingSessionID )
        {
            case nsOrderMessageDefine::tsOffHour: return nsOrderMessageDefine::tsOffHour;
            case nsOrderMessageDefine::tsNormal:  return nsOrderMessageDefine::tsNormal;
            case nsOrderMessageDefine::tsAuto:
            default:                              return nsOrderMessageDefine::tsAuto;
        }
    }
    else
    {
        if( FTradingSessionID == nsOrderMessageDefine::tsAuto )
            return nsOrderMessageDefine::tsNormal;
        return FTradingSessionID;
    }
}
//---------------------------------------------------------------------------
const char* TNewOrderMessage::GetExchangeCode( void )
{
    switch( FMarket )
    {
        case nsOrderMessageDefine::mTWFutures:
        case nsOrderMessageDefine::mTWOptions: if( FExchangeCode != "TAIFEX" )
                                                   FExchangeCode = "TAIFEX";
                                               break;
        case nsOrderMessageDefine::mTSE:       if( FExchangeCode != "TWSE" )
                                                   FExchangeCode = "TWSE";
                                               break;
        case nsOrderMessageDefine::mOTC:       if( FExchangeCode != "OTC" )
                                                   FExchangeCode = "OTC";
											   break;
		case nsOrderMessageDefine::mES:        if( FExchangeCode != "ES" )
												   FExchangeCode = "ES";
											   break;
        default:                               break;
    }
    return FExchangeCode.c_str();
}
//---------------------------------------------------------------------------
