<template>
  <div class="app-container">
    <el-card shadow="always">
      <el-form :model="queryParams" :inline="true" label-width="88px">
        <el-form-item label="Project Name" prop="PrjName">
          <el-input v-model="queryParams.PrjName" placeholder="Enter project name" clearable size="small" style="width: 220px" @keyup.enter="handleQuery" />
        </el-form-item>
        <el-form-item label="Project Code" prop="PrjCode">
          <el-input v-model="queryParams.PrjCode" placeholder="Enter project code" clearable size="small" style="width: 220px" @keyup.enter="handleQuery" />
        </el-form-item>
        <el-form-item label="Project Status" prop="PrjStatus">
          <el-input v-model="queryParams.PrjStatus" placeholder="Enter project status" clearable size="small" style="width: 220px" @keyup.enter="handleQuery" />
        </el-form-item>
        <el-form-item label="Manager" prop="Manager">
          <el-input v-model="queryParams.Manager" placeholder="Enter manager" clearable size="small" style="width: 220px" @keyup.enter="handleQuery" />
        </el-form-item>
        <el-form-item>
          <el-button type="primary" icon="el-icon-search" size="mini" @click="handleQuery">Search</el-button>
          <el-button icon="el-icon-refresh" size="mini" @click="resetQuery">Reset</el-button>
        </el-form-item>
      </el-form>

      <el-row :gutter="10" class="mb8">
        <el-col :span="1.5">
          <el-button type="primary" plain icon="el-icon-plus" size="mini" @click="onOpenAddModule">Add</el-button>
        </el-col>
        <el-col :span="1.5">
          <el-button type="danger" plain icon="el-icon-delete" size="mini" :disabled="multiple" @click="onTableRowDel()">Delete</el-button>
        </el-col>
      </el-row>

      <el-table v-loading="loading" :data="tableData" @selection-change="handleSelectionChange">
        <el-table-column type="selection" width="55" align="center" />
        <el-table-column label="ID" align="center" prop="Id" width="80" />
        <el-table-column label="Project Name" align="center" prop="PrjName" min-width="160" />
        <el-table-column label="Project Code" align="center" prop="PrjCode" min-width="140" />
        <el-table-column label="Project Type" align="center" prop="PrjType" width="100" />
        <el-table-column label="Project Status" align="center" prop="PrjStatus" width="120" />
        <el-table-column label="Manager" align="center" prop="Manager" width="120" />
        <el-table-column label="Money" align="center" prop="Money" width="100" />
        <el-table-column label="Start Date" align="center" prop="StartDate" width="170" />
        <el-table-column label="End Date" align="center" prop="EndDate" width="170" />
        <el-table-column label="Actions" align="center" width="160" class-name="small-padding fixed-width">
          <template #default="scope">
            <el-button size="mini" type="text" icon="el-icon-edit" @click="onOpenEditModule(scope.row)">Edit</el-button>
            <el-button size="mini" type="text" icon="el-icon-delete" @click="onTableRowDel(scope.row)">Delete</el-button>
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
import { listProject, delProject } from "/@/api/research/project";
import EditModule from "./component/editModule.vue";

export default {
  name: "researchProject",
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
      queryParams: {
        pageNum: 1,
        pageSize: 10,
        PrjName: undefined as string | undefined,
        PrjCode: undefined as string | undefined,
        PrjStatus: undefined as string | undefined,
        Manager: undefined as string | undefined,
      },
    });

    const handleQuery = () => {
      state.loading = true;
      listProject(state.queryParams)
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
      state.queryParams.PrjName = undefined;
      state.queryParams.PrjCode = undefined;
      state.queryParams.PrjStatus = undefined;
      state.queryParams.Manager = undefined;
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

    const onOpenAddModule = () => {
      state.title = "Add Research Project";
      editModuleRef.value.openDialog({});
    };

    const onOpenEditModule = (row: any) => {
      state.title = "Edit Research Project";
      editModuleRef.value.openDialog(row);
    };

    const onTableRowDel = (row?: any) => {
      const ids = row?.Id ? [row.Id] : state.ids;
      ElMessageBox({
        message: 'Confirm delete project ids: "' + ids + '"?',
        title: "Warning",
        showCancelButton: true,
        confirmButtonText: "Confirm",
        cancelButtonText: "Cancel",
        type: "warning",
      }).then(() => {
        return delProject(ids).then(() => {
          ElMessage.success("Deleted successfully");
          handleQuery();
        });
      });
    };

    const handleSelectionChange = (selection: any[]) => {
      state.ids = selection.map((item: any) => item.Id);
      state.multiple = !selection.length;
    };

    onMounted(() => {
      handleQuery();
      proxy.mittBus.on("onEditResearchProjectModule", handleQuery);
    });

    onUnmounted(() => {
      proxy.mittBus.off("onEditResearchProjectModule");
    });

    return {
      editModuleRef,
      handleQuery,
      resetQuery,
      handleCurrentChange,
      handleSizeChange,
      handleSelectionChange,
      onOpenAddModule,
      onOpenEditModule,
      onTableRowDel,
      ...toRefs(state),
    };
  },
};
</script>
