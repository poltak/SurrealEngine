
#include "Precomp.h"
#include "UActor.h"
#include "Package/PackageManager.h"
#include "Packages/ConSys/UConversation.h"
#include "Packages/ConSys/UConversationList.h"
#include "Packages/ConSys/UConListItem.h"
#include "Packages/ConSys/UConItem.h"
#include "Engine.h"

void UActor::DeusExConBindEvents()
{
	auto mission = UObject::Cast<UConversationList>(engine->GetDeusExMission());
	if (!mission)
		return;

	UClass* clsConListItem = engine->packages->FindClass("ConSys.ConListItem");
	UConListItem* conListItem = nullptr;

	auto bind = [&](NameString name)
	{
		if (name.IsNone())
			return;
		for (UConItem* item = mission->conversations(); item; item = item->Next())
		{
			auto conversation = UObject::Cast<UConversation>(item->ConObject());
			if (NameString(conversation->conOwnerName()) != name)
				continue;

			auto newItem = UObject::Cast<UConListItem>(engine->LevelPackage->NewObject(NameString(), clsConListItem, ObjectFlags::Transient, true));
			newItem->con() = conversation;
			newItem->Next() = conListItem;
			conListItem = newItem;
			// ConPlay rebinds shared lines to the actor that started the conversation.
			conversation->ownerRefCount()++;
		}
	};

	NameString bindName = BindName();
	NameString barkName = BarkBindName();
	bind(bindName);
	if (barkName != bindName)
		bind(barkName);
	ConListItems() = conListItem;
}
