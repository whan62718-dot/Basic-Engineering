<template>
  <div class="app-container">
    <el-card shadow="always">
      <el-form :model="queryParams" :inline="true" label-width="88px">
        <el-form-item label="Device Code" prop="DeviceCode">
          <el-input
            v-model="queryParams.DeviceCode"
            placeholder="Enter device code"
            clearable
            size="small"
            style="width: 240px"
            @keyup.enter="handleQuery"
          />
        </el-form-item>
        <el-form-item label="Model" prop="Model">
          <el-input
            v-model="queryParams.Model"
            placeholder="Enter device model"
            clearable
            size="small"
            style="width: 240px"
            @keyup.enter="handleQuery"
          />
        </el-form-item>
        <el-form-item label="Status" prop="Status">
          <el-select
            v-model="queryParams.Status"
            placeholder="Select status"
            clearable
            size="small"
            style="width: 240px"
          >
            <el-option
              v-for="dict in statusOptions"
              :key="dict.dictValue"
              :label="dict.dictLabel"
              :value="dict.dictValue"
            />
          </el-select>
        </el-form-item>
        <el-form-item>
          <el-button type="primary" icon="el-icon-search" size="mini" @click="handleQuery">Search</el-button>
          <el-button icon="el-icon-refresh" size="mini" @click="resetQuery">Reset</el-button>
        </el-form-item>
      </el-form>

      <el-row :gutter="10" class="mb8">
        <el-col :span="1.5">
          <el-button
            type="primary"
            plain
            icon="el-icon-plus"
            size="mini"
            v-auth="'device:falldowndevice:add'"
            @click="onOpenAddModule"
          >Add</el-button>
        </el-col>
        <el-col :span="1.5">
          <el-button
            type="danger"
            plain
            icon="el-icon-delete"
            size="mini"
            v-auth="'device:falldowndevice:delete'"
            :disabled="multiple"
            @click="onTabelRowDel()"
          >Delete</el-button>
        </el-col>
      </el-row>

      <el-table v-loading="loading" :data="tableData" @selection-change="handleSelectionChange">
        <el-table-column type="selection" width="55" align="center" />
        <el-table-column label="Device Code" align="center" prop="DeviceCode" />
        <el-table-column label="Model" align="center" prop="Model" />
        <el-table-column label="Contact Phones" align="center" prop="ContactPhones" />
        <el-table-column label="Phone" align="center" prop="Phone" />
        <el-table-column label="Status" align="center" prop="Status">
          <template #default="scope">
            <el-tag :type="scope.row.Status === '1' ? 'danger' : 'success'" disable-transitions>
              {{ statusFormat(scope.row) }}
            </el-tag>
          </template>
        </el-table-column>
        <el-table-column label="Actions" align="center" class-name="small-padding fixed-width">
          <template #default="scope">
            <el-button
              size="mini"
              type="text"
              icon="el-icon-edit"
              v-auth="'device:falldowndevice:edit'"
              @click="onOpenEditModule(scope.row)"
            >Edit</el-button>
            <el-button
              size="mini"
              type="text"
              icon="el-icon-delete"
              v-auth="'device:falldowndevice:delete'"
              @click="onTabelRowDel(scope.row)"
            >Delete</el-button>
          </template>
        </el-table-column>
      </el-table>

      <div v-show="total > 0">
        <el-divider></el-divider>
        <el-pagination
          background
          :total="total"
          :current-page="queryParams.pageNum"
          :page-size="queryParams.pageSize"
          layout="total, sizes, prev, pager, next, jumper"
          @size-change="handleSizeChange"
          @current-change="handleCurrentChange"
        />
      </div>
    </el-card>
    <EditModule ref="editModuleRef" :title="title" />
  </div>
</template>

<script lang="ts">
import { ref, toRefs, reactive, onMounted, getCurrentInstance, onUnmounted } from "vue";
import { ElMessageBox, ElMessage } from "element-plus";
import { listFalldownDevice, delFalldownDevice } from "/@/api/device/falldowndevice";
import EditModule from "./component/editModule.vue";

export default {
  name: "falldownDevice",
  components: { EditModule },
  setup() {
    const { proxy } = getCurrentInstance() as any;
    const editModuleRef = ref();
    const state = reactive({
      loading: true,
      ids: [] as number[],
      multiple: true,
      title: "",
      tableData: [] as any[],
      total: 0,
      statusOptions: [] as any[],
      queryParams: {
        pageNum: 1,
        pageSize: 10,
        DeviceCode: undefined as string | undefined,
        Model: undefined as string | undefined,
        Status: undefined as string | undefined,
      },
    });

    const handleQuery = () => {
      state.loading = true;
      listFalldownDevice(state.queryParams)
        .then((response: any) => {
          state.tableData = response.data.data || [];
          state.total = response.data.total || 0;
          state.loading = false;
        })
        .catch(() => {
          state.loading = false;
        });
    };

    const resetQuery = () => {
      state.queryParams.DeviceCode = undefined;
      state.queryParams.Model = undefined;
      state.queryParams.Status = undefined;
      state.queryParams.pageNum = 1;
      handleQuery();
    };

    const handleCurrentChange = (val: number) => {
      state.queryParams.pageNum = val;
      handleQuery();
    };

    const handleSizeChange = (val: number) => {
      state.queryParams.pageSize = val;
      handleQuery();
    };

    const statusFormat = (row: any) => {
      return proxy.selectDictLabel(state.statusOptions, row.Status);
    };

    const onOpenAddModule = () => {
      state.title = "Add Falldown Device";
      editModuleRef.value.openDialog({});
    };

    const onOpenEditModule = (row: any) => {
      state.title = "Edit Falldown Device";
      editModuleRef.value.openDialog(row);
    };

    const onTabelRowDel = (row?: any) => {
      const ids = row?.Id ? [row.Id] : state.ids;
      ElMessageBox({
        message: 'Confirm delete device ids: "' + ids + '"?',
        title: "Warning",
        showCancelButton: true,
        confirmButtonText: "Confirm",
        cancelButtonText: "Cancel",
        type: "warning",
      }).then(() => {
        return delFalldownDevice(ids).then(() => {
          handleQuery();
          ElMessage.success("Deleted successfully");
        });
      });
    };

    const handleSelectionChange = (selection: any[]) => {
      state.ids = selection.map((item: any) => item.Id);
      state.multiple = !selection.length;
    };

    onMounted(() => {
      handleQuery();
      proxy.getDicts("sys_normal_disable").then((response: any) => {
        state.statusOptions = response.data;
      });
      proxy.mittBus.on("onEditPostModule", handleQuery);
    });

    onUnmounted(() => {
      proxy.mittBus.off("onEditPostModule");
    });

    return {
      editModuleRef,
      handleSelectionChange,
      handleQuery,
      handleCurrentChange,
      handleSizeChange,
      resetQuery,
      statusFormat,
      onOpenAddModule,
      onOpenEditModule,
      onTabelRowDel,
      ...toRefs(state),
    };
  },
};
</script>
