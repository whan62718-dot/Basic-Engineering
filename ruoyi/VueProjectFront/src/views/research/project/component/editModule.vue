<template>
  <div class="system-menu-container">
    <el-dialog v-model="isShowDialog" width="820px">
      <template #title>
        <div style="font-size: large" v-drag="['.system-menu-container .el-dialog', '.system-menu-container .el-dialog__header']">{{ title }}</div>
      </template>
      <el-form
        ref="ruleFormRef"
        :model="ruleForm"
        :rules="ruleRules"
        size="small"
        label-width="100px"
      >
        <el-row :gutter="20">
          <el-col :span="12">
            <el-form-item label="Project Name" prop="PrjName">
              <el-input v-model="ruleForm.PrjName" placeholder="Enter project name" />
            </el-form-item>
          </el-col>
          <el-col :span="12">
            <el-form-item label="Project Code" prop="PrjCode">
              <el-input v-model="ruleForm.PrjCode" placeholder="Enter project code" />
            </el-form-item>
          </el-col>
          <el-col :span="12">
            <el-form-item label="Project Type" prop="PrjType">
              <el-input-number v-model="ruleForm.PrjType" :min="0" controls-position="right" style="width: 100%" />
            </el-form-item>
          </el-col>
          <el-col :span="12">
            <el-form-item label="Project Status" prop="PrjStatus">
              <el-input v-model="ruleForm.PrjStatus" placeholder="Enter project status" />
            </el-form-item>
          </el-col>
          <el-col :span="12">
            <el-form-item label="Manager" prop="Manager">
              <el-input v-model="ruleForm.Manager" placeholder="Enter manager" />
            </el-form-item>
          </el-col>
          <el-col :span="12">
            <el-form-item label="Money" prop="Money">
              <el-input-number v-model="ruleForm.Money" :min="0" controls-position="right" style="width: 100%" />
            </el-form-item>
          </el-col>
          <el-col :span="12">
            <el-form-item label="Start Date" prop="StartDate">
              <el-date-picker
                v-model="ruleForm.StartDate"
                type="datetime"
                value-format="YYYY-MM-DD HH:mm:ss"
                placeholder="Select start date"
                style="width: 100%"
              />
            </el-form-item>
          </el-col>
          <el-col :span="12">
            <el-form-item label="End Date" prop="EndDate">
              <el-date-picker
                v-model="ruleForm.EndDate"
                type="datetime"
                value-format="YYYY-MM-DD HH:mm:ss"
                placeholder="Select end date"
                style="width: 100%"
              />
            </el-form-item>
          </el-col>
          <el-col :span="24">
            <el-form-item label="Description" prop="PrjDesc">
              <el-input v-model="ruleForm.PrjDesc" type="textarea" :rows="3" placeholder="Enter description" />
            </el-form-item>
          </el-col>
          <el-col :span="24">
            <el-form-item label="Remark" prop="Remark">
              <el-input v-model="ruleForm.Remark" type="textarea" :rows="2" placeholder="Enter remark" />
            </el-form-item>
          </el-col>
        </el-row>
      </el-form>
      <template #footer>
        <span class="dialog-footer">
          <el-button @click="onCancel" size="small">Cancel</el-button>
          <el-button type="primary" @click="onSubmit" size="small">Confirm</el-button>
        </span>
      </template>
    </el-dialog>
  </div>
</template>

<script lang="ts">
import { reactive, toRefs, ref, unref, getCurrentInstance } from "vue";
import { ElMessage } from "element-plus";
import { addProject, updateProject } from "/@/api/research/project";

export default {
  name: "editResearchProject",
  props: {
    title: {
      type: String,
      default: () => "",
    },
  },
  setup() {
    const { proxy } = getCurrentInstance() as any;
    const ruleFormRef = ref<HTMLElement | null>(null);
    const state = reactive({
      isShowDialog: false,
      ruleForm: {
        Id: 0,
        PrjName: "",
        PrjCode: "",
        PrjType: 0 as number | null,
        PrjStatus: "",
        PrjDesc: "",
        StartDate: "",
        EndDate: "",
        Manager: "",
        Money: 0 as number | null,
        Remark: "",
      },
      ruleRules: {
        PrjName: [{ required: true, message: "Project name is required", trigger: "blur" }],
        PrjCode: [{ required: true, message: "Project code is required", trigger: "blur" }],
      },
    });

    const initForm = () => {
      state.ruleForm.Id = 0;
      state.ruleForm.PrjName = "";
      state.ruleForm.PrjCode = "";
      state.ruleForm.PrjType = 0;
      state.ruleForm.PrjStatus = "";
      state.ruleForm.PrjDesc = "";
      state.ruleForm.StartDate = "";
      state.ruleForm.EndDate = "";
      state.ruleForm.Manager = "";
      state.ruleForm.Money = 0;
      state.ruleForm.Remark = "";
    };

    const openDialog = (row: any) => {
      if (row && row.Id) {
        state.ruleForm.Id = row.Id;
        state.ruleForm.PrjName = row.PrjName || "";
        state.ruleForm.PrjCode = row.PrjCode || "";
        state.ruleForm.PrjType = row.PrjType ?? 0;
        state.ruleForm.PrjStatus = row.PrjStatus || "";
        state.ruleForm.PrjDesc = row.PrjDesc || "";
        state.ruleForm.StartDate = row.StartDate || "";
        state.ruleForm.EndDate = row.EndDate || "";
        state.ruleForm.Manager = row.Manager || "";
        state.ruleForm.Money = row.Money ?? 0;
        state.ruleForm.Remark = row.Remark || "";
      } else {
        initForm();
      }
      state.isShowDialog = true;
    };

    const closeDialog = (row?: object) => {
      proxy.mittBus.emit("onEditResearchProjectModule", row);
      state.isShowDialog = false;
    };

    const onCancel = () => {
      closeDialog();
    };

    const onSubmit = () => {
      const formWrap = unref(ruleFormRef) as any;
      if (!formWrap) return;
      formWrap.validate((valid: boolean) => {
        if (!valid) return;
        const requestData = { ...state.ruleForm };
        const request = requestData.Id ? updateProject(requestData) : addProject(requestData);
        request.then(() => {
          ElMessage.success(requestData.Id ? "Updated successfully" : "Created successfully");
          closeDialog(requestData);
        });
      });
    };

    return {
      ruleFormRef,
      openDialog,
      closeDialog,
      onCancel,
      onSubmit,
      initForm,
      ...toRefs(state),
    };
  },
};
</script>
