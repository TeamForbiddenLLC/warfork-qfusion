/*
Copyright (C) 2013 Victor Luchits

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/
#include "ui_precompiled.h"
#include "kernel/ui_common.h"
#include "kernel/ui_utils.h"
#include "datasources/ui_gameajax_datasource.h"

#define GAMEAJAX_SOURCE	"gameajax"

using namespace Rocket::Core;
using namespace Rocket::Controls;

namespace WSWUI
{

typedef std::map<std::string, std::string> Row;

class Table
{
public:
	Table( const std::string &name ) : name( name ) {
	}

	~Table() {
		rows.clear();
	}

	std::string GetName( void ) const {
		return name;
	}

	size_t GetNumRows( void ) const {
		return rows.size();
	}

	void AddRow( const Row &row ) {
		rows.push_back( row );
	}

	void GetRocketRow( StringList &rocketRow, int row_index, const StringList& cols ) const {
		RowsList::const_iterator r_it = rows.begin();
		std::advance( r_it, row_index );
		if( r_it == rows.end() ) {;
			return;
		}

		const Row &row = *r_it;
		for( StringList::const_iterator it = cols.begin(); it != cols.end(); ++it ) {
			Row::const_iterator v = row.find( (*it).CString() );
			rocketRow.push_back( v == row.end() ? "" : v->second.c_str() );
		}
	}

	private:
		std::string name;
		typedef std::vector<Row> RowsList;
		RowsList rows;
};

class DynTable: public Table
{
public:
	DynTable( const std::string &name, unsigned int updateTime, const std::string &baseURL ) 
		: Table( name ), updateTime( updateTime ), baseURL( baseURL )
	{
	}

	unsigned int GetUpdateTime() const {
		return updateTime;
	}

	void SetUpdateTime( unsigned int time ) {
		updateTime = time;
	}

	const std::string GetBaseURL() const {
		return baseURL;
	}

private:
	unsigned int updateTime;
	std::string baseURL;
};

// ============================================================================

GameAjaxDataSource::GameAjaxDataSource() : DataSource( GAMEAJAX_SOURCE )
{
}

GameAjaxDataSource::~GameAjaxDataSource( void )
{
	for( DynTableList::iterator it = tableList.begin(); it != tableList.end(); ++it ) {
		if( it->second ) {
			if( it->second->table ) {
				__delete__( it->second->table );
			}
			if( it->second->fetchingTable ) {
				__delete__( it->second->fetchingTable );
			}
			__delete__( it->second );
		}
	}
	tableList.clear();
}

void GameAjaxDataSource::GetRow( StringList &row, const String &table, int row_index, const StringList& cols )
{
	DynTableList::const_iterator it = tableList.find( table.CString() );
	if( it == tableList.end() || !it->second || !it->second->table ) {
		return;
	}
	it->second->table->GetRocketRow( row, row_index, cols );
}

int GameAjaxDataSource::GetNumRows( const String &tableName )
{
	unsigned int now = trap::Milliseconds();

	char baseURL[1024];
	trap::GetBaseServerURL( baseURL, sizeof( baseURL ) );

	std::string stdTableName = tableName.CString();
	DynTableFetcher *fetcher = NULL;
	DynTable *oldTable = NULL;

	DynTableList::iterator t_it = tableList.find( stdTableName );
	if( t_it != tableList.end() && t_it->second ) {
		fetcher = t_it->second;
		oldTable = fetcher->table;

		// return cached counter
		if( oldTable && oldTable->GetBaseURL() == baseURL &&
			( now - oldTable->GetUpdateTime() ) < static_cast<unsigned int>( UPDATE_INTERVAL ) ) {
			return static_cast<int>( oldTable->GetNumRows() );
		}

		if( oldTable && oldTable->GetBaseURL() != baseURL ) {
			__delete__( oldTable );
			fetcher->table = NULL;
			oldTable = NULL;
		}

		if( fetcher->fetchingTable ) {
			if( fetcher->fetchingTable->GetBaseURL() == baseURL &&
				( now - fetcher->fetchingTable->GetUpdateTime() ) < static_cast<unsigned int>( UPDATE_INTERVAL ) ) {
				return oldTable ? static_cast<int>( oldTable->GetNumRows() ) : 0;
			}
			__delete__( fetcher->fetchingTable );
			fetcher->fetchingTable = NULL;
		}
	}

	// trigger AJAX-style query to server
	DynTable *pending = __new__( DynTable )( stdTableName, now, baseURL );
	if( fetcher ) {
		fetcher->fetchingTable = pending;
	} else {
		tableList[stdTableName] = __new__( DynTableFetcher )( NULL, pending );
	}

	trap::Cmd_ExecuteText( EXEC_APPEND, va( "ajax \"%s\"", stdTableName.c_str() ) );

	return oldTable ? static_cast<int>( oldTable->GetNumRows() ) : 0;
}

void GameAjaxDataSource::FlushCache( void )
{
	std::vector<std::string> tables;
	tables.reserve( tableList.size() );
	for( DynTableList::iterator it = tableList.begin(); it != tableList.end(); ++it ) {
		tables.push_back( it->first );
		if( it->second ) {
			if( it->second->table ) {
				__delete__( it->second->table );
			}
			if( it->second->fetchingTable ) {
				__delete__( it->second->fetchingTable );
			}
			__delete__( it->second );
		}
	}
	tableList.clear();

	for( size_t i = 0; i < tables.size(); ++i ) {
		this->NotifyRowChange( String( tables[i].c_str() ) );
	}
}

void GameAjaxDataSource::AjaxResponse( const char *resource, const char *resp )
{
	if( !resource || !resp ) {
		return;
	}

	DynTableList::iterator it = this->tableList.find( resource );
	if( it == this->tableList.end() || !it->second || !it->second->fetchingTable ) {
		return;
	}

	DynTableFetcher *fetcher = it->second;
	DynTable *table = fetcher->fetchingTable;

	if( !strncmp( resp, "DONE", 4 ) ) {
		fetcher->fetchingTable = NULL;
		table->SetUpdateTime( trap::Milliseconds() );
		if( fetcher->table ) {
			__delete__( fetcher->table );
		}
		fetcher->table = table;
		String rocketTableName( table->GetName().c_str() );
		this->NotifyRowChange( rocketTableName );
		return;
	}

	// parse server response:
	// key\value\key\value\key\value\key\value\ ...
	std::vector<char> data( resp, resp + strlen( resp ) + 1 );
	std::string key, value;

	char *pch = strtok( &data[0], "\\" );
	Row row;
	while( pch != NULL ) {
		key = pch;
		pch = strtok( NULL, "\\" );
		if( pch == NULL ) {
			break;
		}
		value = pch;
		pch = strtok( NULL, "\\" );
		row.insert( { key, value } );
	}
	table->AddRow( row );
}

}
