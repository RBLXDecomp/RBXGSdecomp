#pragma once
#include <vector>

namespace RBX
{
	template<typename Associated>
	class Association
	{
	public:
		class Item
		{
		public:
			virtual ~Item();
		};

		template<typename T>
		class TItem : public Item
		{
		public:
			T t;
  
		public:
			TItem();
		};

	private:
		std::vector<Item*> items;
  
	public:
		~Association()
		{
			std::vector<Item*>::iterator it = items.begin();
			std::vector<Item*>::iterator end = items.end();

			while(it != end)
			{
				delete (*it);
				it++;
			}
		}
  
	private:
		static size_t& count()
		{
			static size_t c = 0;
			return c;
		}

		template<typename T>
		size_t index() const
		{
			static const size_t i = count()++;
			return i;
		}

	public:
		template<typename T>
		bool contains() const
		{
			return items.size() > index<T>() && items[index<T>()] != NULL;
		}

		template<typename T>
		bool find(T*& t) const
		{
			t = NULL;

			if (items.size() > index<T>())
			{
				TItem<T>* val = static_cast<TItem<T>*>(items[index<T>()]);
				if (val)
					t = &val->t;
			}

			return t != NULL;
		}

		template<typename T>
		T& get();

		template<typename T, typename P0>
		T& get(P0 param0);

		template<typename T>
		void remove()
		{
			if (items.size() > index<T>())
			{
				delete items[index<T>()];
				items[index<T>()] = NULL;
			}
		}
	};
}
