//---------------------------------------------------------------------------
#pragma hdrstop

#include "OrderStore_OCO.h"
#include <algorithm>
#pragma package(smart_init)
//---------------------------------------------------------------------------
// ValidCtrCheck is used to assure that the components created do not have
// any pure virtual functions.
//
//---------------------------------------------------------------------------
static inline void ValidCtrCheck(TOrderStore_OCO *)
{
	new TOrderStore_OCO(NULL, NULL, NULL);
}
//---------------------------------------------------------------------------
__fastcall TOrderStore_OCO::TOrderStore_OCO(
	TComponent* Owner,
	TCMarketDataStore* MarketDataStore,
	TOrderStore* OrderStore)
	: TComponent(Owner)
    , FStrategyNum(0)
{
	FMarketDataStore = MarketDataStore;
	FOrderStore = OrderStore;
	FOrderStore->AddOrderMessageListener(this);
}
//---------------------------------------------------------------------------
__fastcall TOrderStore_OCO::~TOrderStore_OCO()
{
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::Subscribe(IOCOOrderStoreListener* Listener)
{
	//Check Listener is exist in FListeners.
	//If exist, remove it and add again.
	if(std::find(FListeners.begin(), FListeners.end(), Listener) != FListeners.end())
		UnSubscribe(Listener);

	FListeners.push_back(Listener);
	SendAllDataToListener(Listener);
	SubscribeMarketDataStore(Listener);
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::UnSubscribe(IOCOOrderStoreListener* Listener)
{
	if(std::find(FListeners.begin(), FListeners.end(), Listener) == FListeners.end())
        return;

	FListeners.remove(Listener);
	if( !CheckListenersHaveSameExchangeAndSymbol(Listener->GetEx(), Listener->GetSymbol()) )
		UnsubscribeMarketDataStore(Listener);
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::SubscribeMarketDataStore(IOCOOrderStoreListener* Listener)
{
	if(FMarketDataStore == NULL)
		return;

	if(Listener->GetEx().IsEmpty() || Listener->GetSymbol().IsEmpty())
		return;

	UFC::AnsiString Ex( Listener->GetEx().c_str() );
	UFC::AnsiString Sym( Listener->GetSymbol().c_str() );
	FMarketDataStore->Subscribe(Ex, Sym, this);
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::UnsubscribeMarketDataStore(IOCOOrderStoreListener* Listener)
{
	if(FMarketDataStore == NULL)
		return;

	UFC::AnsiString Ex( Listener->GetEx().c_str() );
	UFC::AnsiString Sym( Listener->GetSymbol().c_str() );
	FMarketDataStore->Unsubscribe(Ex, Sym, this);
}
//---------------------------------------------------------------------------
bool __fastcall TOrderStore_OCO::CheckListenersHaveSameExchangeAndSymbol(
	const AnsiString Ex,
	const AnsiString Symbol)
{
	for( std::list<IOCOOrderStoreListener*>::iterator it = FListeners.begin(); it != FListeners.end(); ++it )
	{
		IOCOOrderStoreListener* Listener = *it;
		if( Listener->GetEx() == Ex && Listener->GetSymbol() == Symbol )
		{
			return true;
		}
	}
	return false;
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::OrderOCO(
	const AnsiString& Caption,
	const AnsiString& Ex,
	const AnsiString& Sym,
	nsOrderMessageDefine::SideEnum Side,
	const double Price,
	int Qty)
{
	AnsiString key = Ex + "_" + Sym;

	// If a pairing OCO for Ex_Sym exists, this is the second leg: complete the pair.
	// Otherwise this is the first leg: create a new pairing OCO.
	std::map<AnsiString, TOCOPair*>::iterator it = FPairingOCO.find(key);
	if( it != FPairingOCO.end() )
		CompletePairingOCO( key, it->second, Side, Price, Qty );
	else
		CreatePairingOCO( key, Caption, Ex, Sym, Side, Price, Qty );
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::CreatePairingOCO(
	const AnsiString& Key,
	const AnsiString& Caption,
	const AnsiString& Ex,
	const AnsiString& Sym,
	nsOrderMessageDefine::SideEnum Side,
	const double Price,
	int Qty)
{
	TOCOPair* pair = new TOCOPair();
	pair->OrderQty1 = Qty;
	pair->ConditionPrice1 = Price;
	pair->OrderSide1 = Side;
	pair->State = OCOState::ocoNone;
	pair->Caption = Caption;
	pair->Ex = Ex;
	pair->Symbol = Sym;
	FPairingOCO[Key] = pair;
	SendDataToListener(Ex, Sym, pair, OCOUpdateType::New);
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::CompletePairingOCO(
	const AnsiString& Key,
	TOCOPair* Pair,
	nsOrderMessageDefine::SideEnum Side,
	const double Price,
	int Qty)
{
	// 如果設定價格跟第一次觸價條件一樣，直接回傳錯誤
	if(Pair->ConditionPrice1 == Price)
	{
		OnOrderOCOFailed(this, Mdcomponentstrings_MD_ORDERBOOK_INVALIDOCOPRICE);
		return;
	}

	double fillPrice = FLastPriceMap[Key];
	OCOOrderType orderType = GetOCOOrderType( Pair->ConditionPrice1, Price, fillPrice );

	Pair->OrderQty2 = Qty;
	Pair->ConditionPrice2 = Price;
	Pair->OrderSide2 = Side;
	Pair->State = OCOState::Pending;
	Pair->StrategyName = GetStrategyName();
	Pair->OrderType = orderType;
	FOCOPairs.push_back( Pair );
	FPairingOCO.erase(Key);

	SendDataToListener(Pair->Ex, Pair->Symbol, Pair, OCOUpdateType::Edit);
}
//---------------------------------------------------------------------------
OCOOrderType __fastcall TOrderStore_OCO::GetOCOOrderType(
	const double ConditionPrice1,
	const double ConditionPrice2,
	const double FillPrice)
{
	if(ConditionPrice1 > FillPrice && ConditionPrice2 > FillPrice)
		return DualUpOrder;
	if(ConditionPrice1 < FillPrice && ConditionPrice2 < FillPrice)
		return DualDownOrder;
	return BracketOrder;
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::CancelPairingOCO(
	const AnsiString& Ex,
	const AnsiString& Sym,
	nsOrderMessageDefine::SideEnum Side,
	const double Price)
{
	AnsiString key = Ex + "_" + Sym;
	std::map<AnsiString, TOCOPair*>::iterator it = FPairingOCO.find(key);
	if (it == FPairingOCO.end())
		return;

	TOCOPair* pair = it->second;
	bool matchFirst  = (pair->OrderSide1 == Side && pair->ConditionPrice1 == Price);
	bool matchSecond = (pair->OrderSide2 == Side && pair->ConditionPrice2 == Price);

	if (!matchFirst && !matchSecond)
		return;

	FPairingOCO.erase(it);
	pair->State = OCOState::Canceled;
	SendDataToListener(Ex, Sym, pair, OCOUpdateType::Delete);
	delete pair;
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::CancelOCO(
		const AnsiString& Ex,
		const AnsiString& Sym,
		nsOrderMessageDefine::SideEnum Side,
		const double Price)
{
    for( std::list<TOCOPair*>::iterator it = FOCOPairs.begin(); it != FOCOPairs.end(); ++it )
	{
		TOCOPair* pair = *it;
		if(pair == NULL)
			continue;

		if(pair->Ex != Ex || pair->Symbol != Sym )
			continue;

		bool matchFirst  = (pair->OrderSide1 == Side && pair->ConditionPrice1 == Price);
		bool matchSecond = (pair->OrderSide2 == Side && pair->ConditionPrice2 == Price);

		if( !matchFirst && !matchSecond )
			continue;

        pair->State = OCOState::Canceled;
		SendDataToListener(Ex, Sym, pair, OCOUpdateType::Edit);
	}
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::DeleteOCO(
	const AnsiString& Ex,
	const AnsiString& Sym,
	nsOrderMessageDefine::SideEnum Side,
	const double Price)
{
	for( std::list<TOCOPair*>::iterator it = FOCOPairs.begin(); it != FOCOPairs.end(); ++it )
	{
		TOCOPair* pair = *it;
		if(pair == NULL)
			continue;

		if(pair->Ex != Ex || pair->Symbol != Sym )
			continue;

		bool matchFirst  = (pair->OrderSide1 == Side && pair->ConditionPrice1 == Price);
		bool matchSecond = (pair->OrderSide2 == Side && pair->ConditionPrice2 == Price);

		if( !matchFirst && !matchSecond )
			continue;

		DeleteOCO(pair);
	}
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::DeleteOCO(TOCOPair* pair)
{
    if(pair->State == OCOState::Triggered)
	{
		TExecution* orderData = pair->OrderData;
		FOrderStore->CancelOrder(
			orderData->GetMarket(),
			orderData->GetExchangeCode(),
			orderData->GetOrderID(),
			s888::ConvertUnicodeToUFCAnsiStr( orderData->GetStrategyName())
			);
	}
	FOCOPairs.remove(pair);
	SendDataToListener(pair->Ex,pair->Symbol, pair, OCOUpdateType::Delete);
	delete pair;
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::SetOCOProperty(int OCOType, int LimitOrderTick)
{
	FOCOType = OCOType;
	FLimitOrderTick = LimitOrderTick;
	if(OnPropertyUpdate != NULL)
		OnPropertyUpdate(this, FOCOType, FLimitOrderTick);
}
//---------------------------------------------------------------------------
bool __fastcall TOrderStore_OCO::UpdateLastPrice(const AnsiString& Ex, const AnsiString& Sym, double LastPrice)
{
	AnsiString key = Ex + "_" + Sym;
	bool isUpdated = false;

	if( FPairingOCO.find(key) != FPairingOCO.end() )
	{
		double oldPrice = FLastPriceMap[key];
		if( oldPrice != LastPrice )
		{
			FLastPriceMap[key] = LastPrice;
			isUpdated = true;
		}
		return isUpdated;
	}

	FLastPriceMap[key] = LastPrice;
	isUpdated = true;

	return isUpdated;
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::RemoveLastPrice(const AnsiString& Ex, const AnsiString& Sym)
{
	AnsiString key = Ex + "_" + Sym;
	FLastPriceMap.erase(key);
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::SendAllDataToListener(IOCOOrderStoreListener* Listener)
{
	AnsiString Ex( Listener->GetEx().c_str() );
	AnsiString Sym( Listener->GetSymbol().c_str() );

	// If Listenser is OCODetail, send all pair
	if(Ex.IsEmpty() && Sym.IsEmpty())
	{
		//send all FOCOPairs data
		for( std::list<TOCOPair*>::iterator it = FOCOPairs.begin(); it != FOCOPairs.end(); ++it )
		{
			TOCOPair* pair = *it;
			if(pair == NULL)
				continue;
			Listener->OnOCOOrderUpdate( pair, OCOUpdateType::New );
		}
		//send all FPairingOCO data
		for( std::map<AnsiString, TOCOPair*>::iterator it = FPairingOCO.begin(); it != FPairingOCO.end(); ++it )
		{
			TOCOPair* pair = it->second;
			if(pair == NULL)
				continue;
			Listener->OnOCOOrderUpdate( pair, OCOUpdateType::New );
		}
		return;
	}

	//send FOCOPairs data
	for( std::list<TOCOPair*>::iterator it = FOCOPairs.begin(); it != FOCOPairs.end(); ++it )
	{
		TOCOPair* pair = *it;
		if(pair == NULL)
			continue;

		if(pair->Ex == Ex && pair->Symbol == Sym )
			Listener->OnOCOOrderUpdate( pair, OCOUpdateType::New );
	}

	// send FPairingOCO data
	AnsiString key = Ex + "_" + Sym;
	if( FPairingOCO.find(key) != FPairingOCO.end() )
	{
		TOCOPair* pair = FPairingOCO[key];
		Listener->OnOCOOrderUpdate( pair, OCOUpdateType::New );
	}
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::SendDataToListener(
	const AnsiString& Ex,
	const AnsiString& Sym,
	TOCOPair* Pair,
	OCOUpdateType Type)
{
	for( std::list<IOCOOrderStoreListener*>::iterator it = FListeners.begin(); it != FListeners.end(); ++it )
	{
		IOCOOrderStoreListener* Listener = *it;
		bool isGlobalListener = Listener->GetEx().IsEmpty() && Listener->GetSymbol().IsEmpty();
		bool matchesExSym = Listener->GetEx() == Ex && Listener->GetSymbol() == Sym;

		if (matchesExSym || isGlobalListener)
			Listener->OnOCOOrderUpdate(Pair, Type);
	}
}
//---------------------------------------------------------------------------
std::list<TOCOPair*>* __fastcall TOrderStore_OCO::GetPriceMatchPairs(
		const AnsiString& Ex,
		const AnsiString& Sym,
		double FillPrice)
{
	std::list<TOCOPair*>* MatchPairs = new std::list<TOCOPair*>();
	for( std::list<TOCOPair*>::iterator it = FOCOPairs.begin(); it != FOCOPairs.end(); ++it )
	{
		TOCOPair* pair = *it;
		if(pair == NULL)
			continue;

		if(pair->Ex != Ex || pair->Symbol != Sym )
			continue;

		bool match = false;
		switch(pair->OrderType)
		{
			case DualUpOrder:
				// FillPrice 大於等於任一觸價條件
				match = (FillPrice >= pair->ConditionPrice1 || FillPrice >= pair->ConditionPrice2);
				break;
			case DualDownOrder:
				// FillPrice 小於等於任一觸價條件
				match = (FillPrice <= pair->ConditionPrice1 || FillPrice <= pair->ConditionPrice2);
				break;
			case BracketOrder:
			default:
			{
				bool match1 = (pair->ConditionPrice1 >= FillPrice && pair->ConditionPrice2 >= FillPrice);
				bool match2 = (pair->ConditionPrice1 <= FillPrice && pair->ConditionPrice2 <= FillPrice);
				match = (match1 || match2);
				break;
			}
		}
		if( !match )
			continue;

		MatchPairs->push_back( pair );
	}
	return MatchPairs;
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::SelectOrderCondition(
	TOCOPair* Pair,
	bool UseFirst,
	int& OrderQty,
	double& MatchPrice,
	SideEnum& Side)
{
	if( UseFirst )
	{
		OrderQty = Pair->OrderQty1;
		MatchPrice = Pair->ConditionPrice1;
		Side = Pair->OrderSide1;
	}
	else
	{
		OrderQty = Pair->OrderQty2;
		MatchPrice = Pair->ConditionPrice2;
		Side = Pair->OrderSide2;
	}
}
//---------------------------------------------------------------------------
// BracketOrder: use the condition closest to FillPrice.
// Trigger condition is checked in GetPriceMatchPairs.
void __fastcall TOrderStore_OCO::GetBracketOrderCondition(
	TOCOPair* Pair,
	double FillPrice,
	int& OrderQty,
	double& MatchPrice,
	SideEnum& Side)
{
	double diff1 = std::fabs(Pair->ConditionPrice1 - FillPrice);
	double diff2 = std::fabs(Pair->ConditionPrice2 - FillPrice);
	SelectOrderCondition( Pair, diff1 < diff2, OrderQty, MatchPrice, Side );
}
//---------------------------------------------------------------------------
// DualUpOrder: always order with the lower-priced condition.
// Trigger condition (FillPrice >= any condition price) is checked in GetPriceMatchPairs.
void __fastcall TOrderStore_OCO::GetDualUpOrderCondition(
	TOCOPair* Pair,
	int& OrderQty,
	double& MatchPrice,
	SideEnum& Side)
{
	bool useFirst = Pair->ConditionPrice1 < Pair->ConditionPrice2;
	SelectOrderCondition( Pair, useFirst, OrderQty, MatchPrice, Side );
}
//---------------------------------------------------------------------------
// DualDownOrder: always order with the higher-priced condition.
// Trigger condition (FillPrice <= any condition price) is checked in GetPriceMatchPairs.
void __fastcall TOrderStore_OCO::GetDualDownOrderCondition(
	TOCOPair* Pair,
	int& OrderQty,
	double& MatchPrice,
	SideEnum& Side)
{
	bool useFirst = Pair->ConditionPrice1 > Pair->ConditionPrice2;
	SelectOrderCondition( Pair, useFirst, OrderQty, MatchPrice, Side );
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::OrderingOCO(std::list<TOCOPair*>* TOCOPairs, double fillPrice)
{
	//loop every pairs and get orderQty, side and price to send order
	for( std::list<TOCOPair*>::iterator it = TOCOPairs->begin(); it != TOCOPairs->end(); ++it )
	{
		TOCOPair* pair = *it;
		if(pair == NULL)
			continue;
		// Pair may be deleted while a nested confirm dialog was shown.
		if( std::find( FOCOPairs.begin(), FOCOPairs.end(), pair ) == FOCOPairs.end() )
			continue;
		if(pair->State != OCOState::Pending || pair->IsSending)
			continue;

		int orderQty;
		double matchPrice;
		SideEnum side;
		switch( pair->OrderType )
		{
			case DualUpOrder:
				GetDualUpOrderCondition( pair, orderQty, matchPrice, side );
				break;
			case DualDownOrder:
				GetDualDownOrderCondition( pair, orderQty, matchPrice, side );
				break;
			case BracketOrder:
			default:
				GetBracketOrderCondition( pair, fillPrice, orderQty, matchPrice, side );
				break;
		}
		// Ordering OCO to market and get NID by reference.
		// NewOrder may show a modal confirm dialog which pumps messages, market data arriving
		// meanwhile re-enters here. Mark pair as sending to avoid placing the same OCO repeatedly.
		bool success;
		pair->IsSending = true;
		try
		{
			success = OrderingOCO(
				pair->Ex,
				pair->Symbol,
				pair->StrategyName,
				side,
				orderQty,
				matchPrice,
				pair->NID );
		}
		catch( ... )
		{
			success = false;
		}
		// Pair may be deleted by user while confirm dialog is shown.
		if( std::find( FOCOPairs.begin(), FOCOPairs.end(), pair ) == FOCOPairs.end() )
		{
			UFC::BufferedLog::Printf( "OrderOCO: pair deleted while sending, Success[%d]", success );
			continue;
		}
		pair->IsSending = false;

		if(!success)
		{
			pair->State = OCOState::Failed;
			SendDataToListener( pair->Ex, pair->Symbol, pair, OCOUpdateType::Edit );
			OnOrderOCOFailed(this, Mdcomponentstrings_MD_ORDERSTORE_OCO_ORDER_NEW_ERROR);
			UFC::BufferedLog::Printf( "OrderOCOFail:%s ", AnsiString( pair->Caption ).c_str() );
			continue;
		}

		pair->State = OCOState::Triggered;
		SendDataToListener( pair->Ex, pair->Symbol, pair, OCOUpdateType::Edit );
	}
}
//---------------------------------------------------------------------------
bool __fastcall TOrderStore_OCO::OrderingOCO(
	const AnsiString& Ex,
	const AnsiString& Sym,
	const AnsiString& StrategyName,
	SideEnum Side,
	int OrderQty,
	double Price,
	UFCType::Int64& NID)
{
	PositionEffectEnum pe = nsOrderMessageDefine::peAuto;
	char twseOrdType = '0';

	nsOrderMessageDefine::OrderTypeEnum orderType;
	switch(FOCOType)
	{
		case 0:
			orderType = nsOrderMessageDefine::otLimit;
			break;
		case 1:
		{
			orderType = nsOrderMessageDefine::otMarket;
			AnsiString ex = Ex;
			AnsiString sym = Sym;
			Price = GetTickPrice(ex, sym, Side, Price, FLimitOrderTick);
			break;
		}
		case 2:
			orderType = nsOrderMessageDefine::otMarketWithProtection;
			break;
	}

	return PlaceOrder(
		Ex,
		Sym,
		Side,
		Price,
		OrderQty,
		orderType,
		pe,
		twseOrdType,
		StrategyName,
		NID);
}
//---------------------------------------------------------------------------
int __fastcall TOrderStore_OCO::GetHoldPosition( const AnsiString& Ex, const AnsiString& Sym)
{
	s888::CPositionStatisticRecord* record = FOrderStore->FindPosStatisticRecByTradeSymbol( Ex, Sym, s888::rwLockForRead);
	// get position by record
	int holdPosition = 	record->GetBuyHoldOpenQuantity(s888::rwLockForRead) -
						record->GetSellHoldOpenQuantity(s888::rwLockForRead);
	return holdPosition;
}
//---------------------------------------------------------------------------
bool __fastcall TOrderStore_OCO::PlaceOrder(
	const AnsiString& Ex,
	const AnsiString& Sym,
	SideEnum side,
	double Price,
	int Qty,
	OrderTypeEnum OrderType,
	PositionEffectEnum PE,
	char TWSEOrdType,
	const AnsiString& StrategyName,
	UFCType::Int64& NID )
{
	if( FOrderStore == NULL || FMarketDataStore == NULL )
		return false;

	BasicInformation* info = FMarketDataStore->GetBasicInformation( Ex, Sym, false );
	if( info == NULL )
		return false;

	MarketEnum market = info->GetMarket();
	EventTypeEnum callPut = (EventTypeEnum)info->GetCallPut();
	double strikePx = info->GetStrikePrice();

	return FOrderStore->NewOrder(
		market,
		Ex,
		Sym,
		side,
		Price,
		Qty,
		OrderType,
		nsOrderMessageDefine::tifROD,
		PE,
		callPut,
		strikePx,
		0,
		0.0,
		StrategyName.c_str(),
		TWSEOrdType,
		NID);
}
//---------------------------------------------------------------------------
double __fastcall TOrderStore_OCO::GetTickPrice(AnsiString& Ex, AnsiString& Sym, SideEnum Side, double Price, int Step )
{
	if( Step == 0 )
		return Price;

	TTickList* TickList = const_cast<TTickList*>( FMarketDataStore->GetTickList( Ex, Sym ) );
	if( TickList == NULL )
		return Price;

	int CurrIndex = TickList->PxToTickIndex( Price, false );
	int TargetIndex = CurrIndex;
	if( Side == nsOrderMessageDefine::sBuy )
		TargetIndex = CurrIndex - Step; // Buy protection moves to higher price.
	else
		TargetIndex = CurrIndex + Step; // Sell protection moves to lower price.
	return TickList->GetPxFromIndex( TargetIndex, false );
}
//---------------------------------------------------------------------------
AnsiString __fastcall TOrderStore_OCO::GetStrategyName(void)
{
	if( FStrategyNum == INT_MAX )
		FStrategyNum = 0;
	else
		FStrategyNum++;
	return AnsiString( FStrategyNum );
}
//---------------------------------------------------------------------------
TOCOPair* __fastcall TOrderStore_OCO::GetMatchedPairFromExecution(TExecution* OrderRootPtr)
{
	if(OrderRootPtr == NULL)
		return NULL;

	for( std::list<TOCOPair*>::iterator it = FOCOPairs.begin(); it != FOCOPairs.end(); ++it )
	{
		TOCOPair* pair = *it;
		if(pair == NULL)
			continue;

		if( pair->StrategyName != OrderRootPtr->GetStrategyName())
			continue;

		if( pair->NID != OrderRootPtr->GetNID())
			continue;

        return pair;
	}
}
//---------------------------------------------------------------------------
void __fastcall TOrderStore_OCO::SetPairState(TOCOPair* pair, OrderStatusEnum orderState)
{
	switch (orderState)
	{
		case nsOrderMessageDefine::osPartiallyFilled:
			pair->State = OCOState::PartialFilled;
			break;
		case nsOrderMessageDefine::osFilled:
			pair->State = OCOState::Filled;
			break;
		case nsOrderMessageDefine::osCanceled:
			pair->State = OCOState::Canceled;
			break;
		case nsOrderMessageDefine::osRejected:
		case nsOrderMessageDefine::osExpired:
			pair->State = OCOState::Failed;
			break;
		default:
			break;
	}
}
//---------------------------------------------------------------------------
// Implement IMarketDataListener function
void TOrderStore_OCO::OnMarketDataUpdate( MarketDataMessage* Msg )
{
	double fillPrice = Msg->GetTradePrice();
	AnsiString Ex( Msg->GetExchange().c_str());
	AnsiString Sym( Msg->GetSymbol().c_str());
	BasicInformation* info = FMarketDataStore->GetBasicInformation(Ex, Sym);
	double bullPrice = info->GetBullPrice();
	double bearPrice = info->GetBearPrice();
	if( fillPrice > bullPrice || fillPrice < bearPrice )
		return;

	bool isPriceUpdate = UpdateLastPrice(Ex, Sym, fillPrice);
	if( !isPriceUpdate )
		return;

	std::list<TOCOPair*>* matchPairs = GetPriceMatchPairs(Ex, Sym, fillPrice);
	OrderingOCO( matchPairs, fillPrice);

	delete matchPairs;
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::OnMarketDataUpdate( MatchInfo* Msg )
{
	double fillPrice = Msg->GetMatchPrice();

	AnsiString Ex( Msg->GetExchange().c_str() );
	AnsiString Sym( Msg->GetSymbol().c_str() );

	bool isPriceUpdate = UpdateLastPrice(Ex, Sym, fillPrice);
	if( !isPriceUpdate )
		return;

	std::list<TOCOPair*>* matchPairs = GetPriceMatchPairs(Ex, Sym, fillPrice);
	OrderingOCO( matchPairs, fillPrice);

	delete matchPairs;
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::OnMarketDataUpdate( BasicData* Msg )
{
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::OnMarketDataUpdate( TotalMatch* Msg )
{
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::OnMarketDataUpdate( DayHighLowPrice* Msg )
{
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::OnMarketDataUpdate( OpeningInfo* Msg )
{
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::OnMarketDataUpdate( OrderBookData* Msg )
{
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::OnMarketDataUpdate( ClosingMarketData* Msg )
{
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::OnMarketDataUpdate( UnderlyingIndexInfo* Msg )
{
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::OnMarketDataUpdate( SumOfOrderInfo* Msg )
{
}
//---------------------------------------------------------------------------
// Implement TOrderMessageListener function
void TOrderStore_OCO::OrderMessageArrived( TExecution* OrderRootPtr )
{
	if (OrderRootPtr == NULL )
		return;

	TOCOPair* pair = GetMatchedPairFromExecution(OrderRootPtr);
	if(pair == NULL)
		return;

	SetPairState(pair, OrderRootPtr->GetOrderStatus());
	pair->OrderData = OrderRootPtr;
	SendDataToListener( pair->Ex, pair->Symbol, pair, OCOUpdateType::Edit );
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::DeleteRejectedOrderRoot( TExecution* OrderRootPtr)
{
	if (OrderRootPtr ==  NULL )
		return;

	TOCOPair* pair = GetMatchedPairFromExecution(OrderRootPtr);
	if(pair == NULL)
		return;

	SetPairState(pair, OrderRootPtr->GetOrderStatus());
	pair->OrderData = OrderRootPtr;
	SendDataToListener( pair->Ex, pair->Symbol, pair, OCOUpdateType::Edit );
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::RefreshDataNotice()
{
}
//---------------------------------------------------------------------------
void TOrderStore_OCO::StopOrderChanged(TExecution* OrderRootPtr, StopOrderStatusEnum StopOrderStatus)
{
}
//---------------------------------------------------------------------------
Classes::TStringList* __fastcall TOrderStore_OCO::GetSymbols( void )
{
	Classes::TStringList* symbols = new Classes::TStringList();
	for( std::list<TOCOPair*>::iterator it = FOCOPairs.begin(); it != FOCOPairs.end(); ++it )
	{
		TOCOPair* pair = *it;
		if(pair == NULL)
			continue;

		if( symbols->IndexOf( pair->Symbol.c_str() ) == -1 )
			symbols->Add( pair->Symbol.c_str() );
	}
	return symbols;
}
//---------------------------------------------------------------------------
__fastcall TOCOPair::TOCOPair(void)
{
    NID = 0;
	OrderType = BracketOrder;
	IsSending = false;
	OrderData = NULL;
}
//---------------------------------------------------------------------------
UnicodeString __fastcall TOCOPair::GetStringField(int index)
{
	UnicodeString ResultString("");
	switch(index)
	{
		case 1:
			if(State == OCOState::Pending)
				ResultString = L"待觸發";
			else if(State == OCOState::Triggered)
				ResultString = L"已觸發";
			else if(State == OCOState::Filled)
				ResultString = L"已成交";
			else if(State == OCOState::PartialFilled)
				ResultString = L"部分成交";
			else if(State == OCOState::Failed)
				ResultString = L"成交失敗";
			else if(State == OCOState::Canceled)
				ResultString = L"已取消";
			break;
		case 2:
			ResultString = Caption;
			break;
		case 3:
			ResultString = IntToStr(OrderQty1);
			break;
		case 4:
			ResultString = FloatToStr(ConditionPrice1);
			break;
		case 5:
            if(OrderSide1 == nsOrderMessageDefine::sBuy)
				ResultString = L"委買";
			else
				ResultString = L"委賣";
			break;
		case 6:
			ResultString = IntToStr(OrderQty2);
			break;
		case 7:
			ResultString = FloatToStr(ConditionPrice2);
			break;
		case 8:
			if(OrderSide2 == nsOrderMessageDefine::sBuy)
				ResultString = L"委買";
			else
				ResultString = L"委賣";
			break;
		case 9:
			break;
	}

	return ResultString;
}
//---------------------------------------------------------------------------
namespace Orderstore_oco
{
	void __fastcall PACKAGE Register()
	{
		TComponentClass classes[1] = {__classid(TOrderStore_OCO)};
		RegisterComponents(L"Speedy", classes, 0);
	}
}
//---------------------------------------------------------------------------
