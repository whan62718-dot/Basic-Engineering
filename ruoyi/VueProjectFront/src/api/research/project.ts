import request from '/@/utils/request';

export function listProject(query: any) {
	return request({
		url: '/ProjectInfo/list',
		method: 'get',
		params: query,
	});
}

export function getProject(Id: number) {
	return request({
		url: '/ProjectInfo/detail?Id=' + Id,
		method: 'get',
	});
}

export function addProject(data: any) {
	return request({
		url: '/ProjectInfo/add',
		method: 'post',
		data,
	});
}

export function updateProject(data: any) {
	return request({
		url: '/ProjectInfo/update',
		method: 'post',
		data,
	});
}

export function delProject(ids: number[]) {
	return request({
		url: '/ProjectInfo/delete',
		method: 'post',
		data: ids,
	});
}
